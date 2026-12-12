// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "cues/CueList.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "PresetManager.h"
#include "dsp/Decibels.h"
#include "flows/FlowManager.h"

#include <QJsonValue>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>
#include <memory>

Q_LOGGING_CATEGORY(lcCues, "luma.cues")

namespace {

// Conecta `signal` y se desconecta sola la primera vez que `predicate` se
// cumple. Devuelve la conexión para poder cancelarla antes.
template <typename Sender, typename Signal, typename Fn>
QMetaObject::Connection connectOnce(Sender* sender, Signal signal, QObject* context, Fn fn)
{
    auto conn = std::make_shared<QMetaObject::Connection>();
    *conn = QObject::connect(sender, signal, context, [conn, fn](auto&&... args) {
        if (fn(std::forward<decltype(args)>(args)...)) QObject::disconnect(*conn);
    });
    return *conn;
}

} // namespace

CueList::CueList(AudioEngine* engine, PresetManager* presets, FlowManager* flows, QObject* parent)
    : QAbstractListModel(parent)
    , m_engine(engine)
    , m_presets(presets)
    , m_flows(flows)
{
    Q_ASSERT_X(m_engine && m_presets, "CueList", "engine and presets must be injected");
    connect(m_engine, &AudioEngine::panicRequested, this, &CueList::cancel);
}

CueList::~CueList() { cancel(); }

// --- Modelo ---

int CueList::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_cues.size());
}

QVariant CueList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_cues.size()) return {};
    const Cue& c = m_cues.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return c.name;
    case IdRole: return c.id;
    case ActionRole: return c.action;
    case ChannelRole: return c.channel;
    case TargetDbRole: return c.targetDb;
    case SecondsRole: return c.seconds;
    case CurveRole: return c.curve;
    case PresetRole: return c.preset;
    case FlowIdRole: return c.flowId;
    case PreWaitRole: return c.preWait;
    case ContinueRole: return c.continueMode;
    case RunningRole: return m_running.contains(c.id);
    default: return {};
    }
}

QHash<int, QByteArray> CueList::roleNames() const
{
    return {
        { IdRole, "cueId" },
        { NameRole, "name" },
        { ActionRole, "action" },
        { ChannelRole, "channel" },
        { TargetDbRole, "targetDb" },
        { SecondsRole, "seconds" },
        { CurveRole, "curve" },
        { PresetRole, "preset" },
        { FlowIdRole, "flowId" },
        { PreWaitRole, "preWait" },
        { ContinueRole, "continueMode" },
        { RunningRole, "running" },
    };
}

int CueList::count() const { return static_cast<int>(m_cues.size()); }
int CueList::standby() const { return m_standby; }
bool CueList::active() const { return m_active; }

void CueList::setStandby(int index)
{
    const int clamped = std::clamp(index, 0, count());
    if (clamped == m_standby) return;
    m_standby = clamped;
    emit standbyChanged();
}

CueList::Cue CueList::cueAt(int index) const
{
    return index >= 0 && index < m_cues.size() ? m_cues.at(index) : Cue {};
}

int CueList::indexOf(const QString& id) const
{
    for (int i = 0; i < m_cues.size(); ++i)
        if (m_cues.at(i).id == id) return i;
    return -1;
}

QVariantMap CueList::cueData(int index) const
{
    return index >= 0 && index < m_cues.size() ? toMap(m_cues.at(index)) : QVariantMap {};
}

// --- Edición ---

void CueList::fromMap(Cue& c, const QVariantMap& d)
{
    if (d.contains(QStringLiteral("name"))) c.name = d.value(QStringLiteral("name")).toString();
    if (d.contains(QStringLiteral("action")))
        c.action = std::clamp(d.value(QStringLiteral("action")).toInt(), int(ActionPlay),
                              int(ActionStopAll));
    if (d.contains(QStringLiteral("channel")))
        c.channel = std::max(0, d.value(QStringLiteral("channel")).toInt());
    if (d.contains(QStringLiteral("targetDb")))
        c.targetDb = std::clamp(d.value(QStringLiteral("targetDb")).toDouble(),
                                double(dsp::k_SilenceDb), double(dsp::k_MaxFaderDb));
    if (d.contains(QStringLiteral("seconds")))
        c.seconds = std::max(0.0, d.value(QStringLiteral("seconds")).toDouble());
    if (d.contains(QStringLiteral("curve"))) c.curve = d.value(QStringLiteral("curve")).toInt();
    if (d.contains(QStringLiteral("preset")))
        c.preset = std::clamp(d.value(QStringLiteral("preset")).toInt(), 0,
                              PresetManager::k_PresetCount - 1);
    if (d.contains(QStringLiteral("flowId")))
        c.flowId = d.value(QStringLiteral("flowId")).toString();
    if (d.contains(QStringLiteral("preWait")))
        c.preWait = std::max(0.0, d.value(QStringLiteral("preWait")).toDouble());
    if (d.contains(QStringLiteral("continueMode")))
        c.continueMode = std::clamp(d.value(QStringLiteral("continueMode")).toInt(),
                                    int(ContinueNone), int(ContinueFollow));
}

QVariantMap CueList::toMap(const Cue& c)
{
    return {
        { QStringLiteral("cueId"), c.id },
        { QStringLiteral("name"), c.name },
        { QStringLiteral("action"), c.action },
        { QStringLiteral("channel"), c.channel },
        { QStringLiteral("targetDb"), c.targetDb },
        { QStringLiteral("seconds"), c.seconds },
        { QStringLiteral("curve"), c.curve },
        { QStringLiteral("preset"), c.preset },
        { QStringLiteral("flowId"), c.flowId },
        { QStringLiteral("preWait"), c.preWait },
        { QStringLiteral("continueMode"), c.continueMode },
    };
}

QString CueList::addCue(const QVariantMap& data, int index)
{
    Cue c;
    c.id = QStringLiteral("c%1").arg(m_nextId++);
    fromMap(c, data);
    if (c.name.isEmpty()) c.name = tr("Cue %1").arg(m_cues.size() + 1);
    const int row = (index < 0 || index > m_cues.size()) ? static_cast<int>(m_cues.size()) : index;
    beginInsertRows({}, row, row);
    m_cues.insert(row, c);
    endInsertRows();
    if (row < m_standby) setStandby(m_standby + 1);
    emit countChanged();
    emit cuesEdited();
    return c.id;
}

bool CueList::updateCue(const QString& id, const QVariantMap& data)
{
    const int row = indexOf(id);
    if (row < 0) return false;
    fromMap(m_cues[row], data);
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx);
    emit cuesEdited();
    return true;
}

bool CueList::removeCue(const QString& id)
{
    const int row = indexOf(id);
    if (row < 0) return false;
    beginRemoveRows({}, row, row);
    m_cues.removeAt(row);
    endRemoveRows();
    if (row < m_standby)
        setStandby(m_standby - 1);
    else
        setStandby(m_standby); // recorta si se ha quedado fuera
    emit countChanged();
    emit cuesEdited();
    return true;
}

bool CueList::moveCue(int from, int to)
{
    if (from < 0 || from >= m_cues.size() || to < 0 || to >= m_cues.size() || from == to)
        return false;
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_cues.move(from, to);
    endMoveRows();
    emit cuesEdited();
    return true;
}

// --- Directo ---

bool CueList::go()
{
    if (m_standby < 0 || m_standby >= m_cues.size()) return false;
    const int index = m_standby;
    setStandby(index + 1);
    fire(index);
    return true;
}

bool CueList::back()
{
    if (m_standby <= 0) return false;
    setStandby(m_standby - 1);
    return true;
}

void CueList::cancel()
{
    ++m_generation;
    for (QTimer* t : std::as_const(m_timers)) t->deleteLater();
    m_timers.clear();
    for (const auto& c : std::as_const(m_watches)) disconnect(c);
    m_watches.clear();
    const QSet<QString> running = m_running;
    for (const QString& id : running) setRunning(id, false);
}

void CueList::fire(int index)
{
    const Cue cue = cueAt(index);
    if (cue.id.isEmpty()) return;
    setRunning(cue.id, true);
    emit cueFired(index);
    qCInfo(lcCues) << "GO" << index << cue.name;

    if (cue.preWait <= 0.0) {
        execute(index);
        return;
    }
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setTimerType(Qt::PreciseTimer);
    const int gen = m_generation;
    const QString id = cue.id;
    connect(timer, &QTimer::timeout, this, [this, timer, gen, id]() {
        m_timers.removeOne(timer);
        timer->deleteLater();
        if (gen != m_generation) return;
        const int row = indexOf(id); // la lista puede haber cambiado
        if (row >= 0) execute(row);
    });
    m_timers.append(timer);
    timer->start(static_cast<int>(cue.preWait * 1000.0));
}

void CueList::execute(int index)
{
    const Cue cue = cueAt(index);
    AudioChannel* ch = m_engine->channelAt(cue.channel);
    const int gen = m_generation;
    const QString id = cue.id;
    const auto done = [this, gen, id]() {
        if (gen != m_generation) return;
        const int row = indexOf(id);
        if (row >= 0) complete(row);
    };

    bool waitForEnd = false;
    switch (cue.action) {
    case ActionPlay:
        if (ch && ch->hasTrack()) {
            ch->play();
            // Termina cuando la pista acaba (en bucle, nunca).
            if (!ch->loop()) {
                waitForEnd = true;
                m_watches.append(
                    connectOnce(ch, &AudioChannel::isPlayingChanged, this, [ch, done]() {
                        if (ch->isPlaying() || ch->isPaused()) return false;
                        done();
                        return true;
                    }));
            }
        }
        break;
    case ActionFadeIn:
    case ActionFadeTo:
    case ActionFadeOut:
        if (ch && ch->hasTrack()) {
            const bool out = cue.action == ActionFadeOut;
            const float target = out ? 0.0f : dsp::dbToGain(static_cast<float>(cue.targetDb));
            if (cue.action == ActionFadeIn && !ch->isPlaying()) {
                ch->setVolume(0.0f);
                ch->play();
            }
            // Un fade in arranca una pista: como «Reproducir», el cue termina cuando
            // la pista acaba (en bucle, al acabar el fundido). «Fundir a» y «Fade out»
            // terminan con el fundido.
            const bool untilTrackEnd = cue.action == ActionFadeIn && !ch->loop();
            waitForEnd = true;
            m_watches.append(connectOnce(ch, &AudioChannel::fadeFinished, this,
                                         [ch, out, untilTrackEnd, done](bool) {
                                             if (out) ch->stop();
                                             if (!untilTrackEnd) done();
                                             return true;
                                         }));
            if (untilTrackEnd)
                m_watches.append(
                    connectOnce(ch, &AudioChannel::isPlayingChanged, this, [ch, done]() {
                        if (ch->isPlaying() || ch->isPaused()) return false;
                        done();
                        return true;
                    }));
            ch->fadeTo(target, cue.seconds, cue.curve, out,
                       out ? AudioChannel::FadeOut : AudioChannel::FadeIn);
        }
        break;
    case ActionStop:
        if (ch) ch->stop();
        break;
    case ActionPause:
        if (ch) ch->pause();
        break;
    case ActionPreset: m_presets->selectPreset(cue.preset); break;
    case ActionFlow:
        if (m_flows && !cue.flowId.isEmpty()) {
            m_flows->runFlow(cue.flowId);
            if (m_flows->running()) {
                waitForEnd = true;
                m_watches.append(
                    connectOnce(m_flows, &FlowManager::runningChanged, this, [this, done]() {
                        if (m_flows->running()) return false;
                        done();
                        return true;
                    }));
            }
        }
        break;
    case ActionStopAll: m_engine->stopAll(); break;
    default: break;
    }

    if (gen != m_generation) return; // la acción ha cancelado la lista (pánico)
    if (cue.continueMode == ContinueAuto) continueAfter(index, ContinueAuto);
    if (!waitForEnd) complete(index);
}

void CueList::complete(int index)
{
    const Cue cue = cueAt(index);
    if (!m_running.contains(cue.id)) return;
    setRunning(cue.id, false);
    emit cueFinished(index);
    if (cue.continueMode == ContinueFollow) continueAfter(index, ContinueFollow);
}

void CueList::continueAfter(int index, int /*mode*/)
{
    // Solo continúa si el siguiente sigue siendo el que está en espera: un GO
    // manual o un BACK entre medias tienen prioridad.
    if (m_standby != index + 1 || m_standby >= m_cues.size()) return;
    go();
}

void CueList::setRunning(const QString& id, bool running)
{
    const bool changed = running ? !m_running.contains(id) : m_running.remove(id);
    if (running) m_running.insert(id);
    if (changed) {
        const int row = indexOf(id);
        if (row >= 0) {
            const QModelIndex idx = index(row);
            emit dataChanged(idx, idx, { RunningRole });
        }
    }
    updateActive();
}

void CueList::updateActive()
{
    const bool active = !m_running.isEmpty();
    if (active == m_active) return;
    m_active = active;
    emit activeChanged();
}

// --- Persistencia ---

QJsonArray CueList::toJson() const
{
    QJsonArray out;
    for (const Cue& c : m_cues) {
        QJsonObject o = QJsonObject::fromVariantMap(toMap(c));
        o.remove(QStringLiteral("cueId"));
        o[QStringLiteral("id")] = c.id;
        out.append(o);
    }
    return out;
}

void CueList::applyJson(const QJsonArray& cues)
{
    cancel();
    beginResetModel();
    m_cues.clear();
    m_nextId = 1;
    for (const QJsonValue& v : cues) {
        const QJsonObject o = v.toObject();
        Cue c;
        c.id = o.value(QStringLiteral("id")).toString();
        fromMap(c, o.toVariantMap());
        if (c.id.isEmpty()) c.id = QStringLiteral("c%1").arg(m_nextId);
        const int n = c.id.mid(1).toInt();
        m_nextId = std::max(m_nextId, n + 1);
        m_cues.append(c);
    }
    endResetModel();
    m_standby = 0;
    emit standbyChanged();
    emit countChanged();
}
