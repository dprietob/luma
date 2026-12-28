// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "SurfaceFeedback.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "ControlCommands.h"
#include "ControlSurfaceManager.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "SurfaceProtocol.h"
#include "SurfaceTransport.h"
#include "TrackTimeline.h"
#include "cues/CueList.h"

#include <QTimer>

#include <algorithm>
#include <cmath>

namespace {

int dbTenths(double db)
{
    if (!std::isfinite(db)) return -960;
    return static_cast<int>(std::lround(std::clamp(db, -96.0, 24.0) * 10.0));
}

QString cueTitle(const CueList::Cue& cue, int index)
{
    return cue.name.isEmpty() ? QString::number(index + 1)
                              : QStringLiteral("%1 · %2").arg(index + 1).arg(cue.name);
}

} // namespace

SurfaceFeedback::SurfaceFeedback(ControlSurfaceManager* manager, SurfaceTransport* transport,
                                 ControlCommands* commands, AudioEngine* engine,
                                 PresetManager* presets, CueList* cues, QObject* parent)
    : QObject(parent)
    , m_manager(manager)
    , m_transport(transport)
    , m_cmd(commands)
    , m_engine(engine)
    , m_presets(presets)
    , m_cues(cues)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(k_IntervalMs);
    connect(m_timer, &QTimer::timeout, this, &SurfaceFeedback::flush);
    m_clock.start();
    if (m_cues) {
        connect(m_cues, &CueList::cueFired, this, [this](int index) { m_lastFired = index; });
        connect(m_cues, &CueList::countChanged, this, [this]() {
            if (m_cues && m_lastFired >= m_cues->count()) m_lastFired = -1;
        });
    }
}

void SurfaceFeedback::start(int strips, int brightness)
{
    m_strips = std::clamp(strips, 1, 64);
    resend();
    m_transport->send(surface::brightness(brightness));
    flush();
    m_timer->start();
}

void SurfaceFeedback::stop()
{
    m_timer->stop();
    m_testing = false;
    resend();
}

void SurfaceFeedback::resend()
{
    m_sent.clear();
    m_time.clear();
}

void SurfaceFeedback::setBrightness(int level)
{
    if (m_timer->isActive()) m_transport->send(surface::brightness(level));
}

void SurfaceFeedback::startTest()
{
    m_testing = true;
    m_test.start();
    flush();
}

bool SurfaceFeedback::testing() const { return m_testing; }

void SurfaceFeedback::buildTest(QHash<QString, QByteArray>* out) const
{
    // Cada tira con un color del arco iris, parpadeando, y un texto conocido.
    for (int s = 1; s <= m_strips; ++s) {
        const QColor c = QColor::fromHsv((s - 1) * 360 / std::max(1, m_strips), 255, 255);
        out->insert(QStringLiteral("N%1").arg(s), surface::name(s, tr("Test %1").arg(s)));
        out->insert(QStringLiteral("R%1").arg(s), surface::color(s, c));
        out->insert(QStringLiteral("S%1").arg(s),
                    surface::state(s, surface::StripPlaying, QStringLiteral("AFELMSP")));
        out->insert(QStringLiteral("V%1").arg(s), surface::level(s, 0, 0));
        out->insert(QStringLiteral("K%1").arg(s), surface::pickup(s, 1, -1));
    }
    out->insert(QStringLiteral("G1"), surface::line(1, tr("Display test")));
    out->insert(QStringLiteral("G2"), surface::line(2, tr("Every LED blinks in its colour")));
    out->insert(QStringLiteral("G3"),
                surface::line(3, QStringLiteral("0123456789 ABCDEFGHIJ ñáé")));
    out->insert(QStringLiteral("G4"), surface::status(9, QStringLiteral("P9 Test"), -60, true));
}

QHash<QString, QByteArray> SurfaceFeedback::snapshot() const
{
    QHash<QString, QByteArray> out;
    if (m_testing) {
        buildTest(&out);
        return out;
    }

    for (int s = 1; s <= m_strips; ++s) {
        const int ch = m_manager->channelForStrip(s);
        const AudioChannel* channel = ch >= 0 && m_engine ? m_engine->channelAt(ch) : nullptr;
        if (!channel) {
            // Tira sin canal (el set va más allá de los canales del proyecto).
            out.insert(QStringLiteral("N%1").arg(s), surface::name(s, QString()));
            out.insert(QStringLiteral("R%1").arg(s), surface::color(s, Qt::black));
            out.insert(QStringLiteral("S%1").arg(s), surface::state(s, surface::StripEmpty, {}));
            out.insert(QStringLiteral("V%1").arg(s), surface::level(s, -960, 0));
            out.insert(QStringLiteral("K%1").arg(s), surface::pickup(s, 0, 0));
            continue;
        }
        int st = surface::StripEmpty;
        if (channel->hasTrack())
            st = channel->isPlaying()  ? surface::StripPlaying
                 : channel->isPaused() ? surface::StripPaused
                                       : surface::StripStopped;
        QString flags;
        const ChannelEffects* fx = channel->effects();
        const QVariantList bands = fx ? fx->eqBands() : QVariantList();
        const bool eq = fx && fx->eqEnabled() &&
                        std::any_of(bands.cbegin(), bands.cend(), [](const QVariant& g) {
                            return std::fabs(g.toDouble()) > 0.01;
                        });
        if (channel->output() != 0) flags += QLatin1Char('A');
        if (fx && (fx->reverbEnabled() || fx->pitchEnabled() || fx->speedEnabled()))
            flags += QLatin1Char('F');
        if (eq) flags += QLatin1Char('E');
        if (channel->loop()) flags += QLatin1Char('L');
        if (channel->muted()) flags += QLatin1Char('M');
        if (channel->solo()) flags += QLatin1Char('S');
        if (channel->pfl()) flags += QLatin1Char('P');

        out.insert(QStringLiteral("N%1").arg(s), surface::name(s, channel->name()));
        out.insert(QStringLiteral("R%1").arg(s), surface::color(s, channel->color()));
        out.insert(QStringLiteral("S%1").arg(s), surface::state(s, st, flags));
        out.insert(QStringLiteral("V%1").arg(s),
                   surface::level(s, dbTenths(channel->volumeDb()),
                                  static_cast<int>(std::lround(channel->pan() * 100.0f))));
        out.insert(QStringLiteral("K%1").arg(s),
                   surface::pickup(s, m_manager->faderDirection(s), m_manager->dialDirection(s)));
    }

    // --- Pantalla general ---
    QString current;
    QString next;
    QString notes;
    if (m_cues) {
        if (m_lastFired >= 0 && m_lastFired < m_cues->count())
            current = cueTitle(m_cues->cueAt(m_lastFired), m_lastFired);
        const int standby = m_cues->standby();
        if (standby >= 0 && standby < m_cues->count()) {
            const CueList::Cue cue = m_cues->cueAt(standby);
            next = cueTitle(cue, standby);
            notes = cue.notes;
        } else if (m_cues->count() > 0) {
            next = tr("End of the cue list");
        }
    }
    const QString hold = m_manager->holdText();
    out.insert(QStringLiteral("G1"), surface::line(1, current));
    out.insert(QStringLiteral("G2"), surface::line(2, next));
    out.insert(QStringLiteral("G3"), surface::line(3, hold.isEmpty() ? notes : hold));

    QString preset;
    if (m_presets) {
        const int p = m_presets->activePreset();
        preset = QStringLiteral("P%1 %2").arg(p + 1).arg(m_presets->presetName(p));
    }
    const double masterDb =
        m_engine && m_engine->masterBus() ? m_engine->masterBus()->channelMasterVolumeDb() : 0.0;
    out.insert(QStringLiteral("G4"),
               surface::status(m_manager->currentSet() + 1, preset, dbTenths(masterDb) / 10,
                               m_cmd && m_cmd->showMode()));
    return out;
}

QByteArray SurfaceFeedback::timeLine(int strip, int channel, int st, bool force)
{
    const AudioChannel* ch = channel >= 0 && m_engine ? m_engine->channelAt(channel) : nullptr;
    const double duration = ch && ch->hasTrack() ? ch->timeline()->durationSeconds() : 0.0;
    const double position = ch ? ch->progress() * duration : 0.0;
    const int durTenths = static_cast<int>(std::lround(duration * 10.0));
    const qint64 now = m_clock.elapsed();

    TimeSent& t = m_time[strip];
    bool send = force || t.state != st || t.duration != durTenths;
    if (!send && st == surface::StripPlaying) {
        // Salto (más de medio segundo respecto a lo previsto) o refresco periódico.
        const double predicted = t.position + (now - t.at) / 1000.0;
        send = std::fabs(predicted - position) > 0.5 || now - t.at >= k_TimeRefreshMs;
    } else if (!send) {
        send = std::fabs(t.position - position) > 0.05; // salto con la tira parada
    }
    if (!send) return {};
    t = { st, position, durTenths, now };
    return surface::time(strip, static_cast<int>(std::lround(position * 10.0)), durTenths);
}

void SurfaceFeedback::flush()
{
    if (m_testing && m_test.elapsed() >= k_TestMs) {
        m_testing = false;
        resend(); // vuelve el estado real entero
    }

    const QHash<QString, QByteArray> now = snapshot();
    QByteArray batch;
    // Orden estable: tiras primero (N, R, S, V, K), luego la pantalla general.
    QStringList keys = now.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString& key : std::as_const(keys)) {
        const QByteArray& line = now.value(key);
        if (m_sent.value(key) == line) continue;
        m_sent.insert(key, line);
        batch += line;
    }
    if (!m_testing) {
        for (int s = 1; s <= m_strips; ++s) {
            const int ch = m_manager->channelForStrip(s);
            const AudioChannel* channel = ch >= 0 && m_engine ? m_engine->channelAt(ch) : nullptr;
            int st = surface::StripEmpty;
            if (channel && channel->hasTrack())
                st = channel->isPlaying()  ? surface::StripPlaying
                     : channel->isPaused() ? surface::StripPaused
                                           : surface::StripStopped;
            // Al cambiar de canal en la tira (otro set) se manda también.
            const bool force =
                m_sent.value(QStringLiteral("T%1ch").arg(s)) != QByteArray::number(ch);
            if (force) m_sent.insert(QStringLiteral("T%1ch").arg(s), QByteArray::number(ch));
            batch += timeLine(s, ch, st, force);
        }
    } else if (m_sent.value(QStringLiteral("Ttest")).isEmpty()) {
        m_sent.insert(QStringLiteral("Ttest"), "1");
        for (int s = 1; s <= m_strips; ++s) batch += surface::time(s, 50 * s, 600);
        m_time.clear();
    }
    if (!batch.isEmpty()) m_transport->send(batch);
}
