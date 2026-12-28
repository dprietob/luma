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

// Curvas de fundido (FadeModes en la interfaz, FadeCurve en el motor).
constexpr int k_CurveCount = 6;

// Por debajo de −60 dB un canal que debería sonar se considera «fader abajo».
constexpr float k_RehearsalSilentGain = 0.001f;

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
    case ChannelsRole: {
        QVariantList out;
        for (int ch : channelsOf(c)) out.append(ch);
        return out;
    }
    case NotesRole: return c.notes;
    case FadeAllRole: return c.fadeAll;
    case UseLevelRole: return c.useLevel;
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
        { ChannelsRole, "channels" },
        { NotesRole, "notes" },
        { FadeAllRole, "fadeAll" },
        { UseLevelRole, "useLevel" },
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
    if (d.contains(QStringLiteral("channel"))) {
        c.channel = std::max(0, d.value(QStringLiteral("channel")).toInt());
        c.channels.clear(); // elegir un canal suelto deja de ser multicanal
    }
    if (d.contains(QStringLiteral("channels"))) {
        QList<int> list;
        for (const QVariant& v : d.value(QStringLiteral("channels")).toList()) {
            const int ch = v.toInt();
            if (ch >= 0 && !list.contains(ch)) list.append(ch);
        }
        if (!list.isEmpty()) {
            c.channel = list.first();
            c.channels = list.size() > 1 ? list : QList<int> {};
        }
    }
    if (d.contains(QStringLiteral("notes"))) c.notes = d.value(QStringLiteral("notes")).toString();
    if (d.contains(QStringLiteral("fadeAll")))
        c.fadeAll = d.value(QStringLiteral("fadeAll")).toBool();
    if (d.contains(QStringLiteral("useLevel")))
        c.useLevel = d.value(QStringLiteral("useLevel")).toBool();
    if (d.contains(QStringLiteral("targetDb")))
        c.targetDb = std::clamp(d.value(QStringLiteral("targetDb")).toDouble(),
                                double(dsp::k_SilenceDb), double(dsp::k_MaxFaderDb));
    if (d.contains(QStringLiteral("seconds")))
        c.seconds = std::max(0.0, d.value(QStringLiteral("seconds")).toDouble());
    if (d.contains(QStringLiteral("curve")))
        c.curve = std::clamp(d.value(QStringLiteral("curve")).toInt(), 0, k_CurveCount - 1);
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
        { QStringLiteral("channels"),
          [&c]() {
              QVariantList out;
              for (int ch : channelsOf(c)) out.append(ch);
              return out;
          }() },
        { QStringLiteral("notes"), c.notes },
        { QStringLiteral("fadeAll"), c.fadeAll },
        { QStringLiteral("useLevel"), c.useLevel },
    };
}

QList<int> CueList::channelsOf(const Cue& cue)
{
    return cue.channels.isEmpty() ? QList<int> { cue.channel } : cue.channels;
}

bool CueList::isChannelAction(int action)
{
    return action == ActionPlay || action == ActionFadeIn || action == ActionFadeTo ||
           action == ActionFadeOut || action == ActionStop || action == ActionPause;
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
    const int gen = m_generation;
    const QString id = cue.id;
    const auto done = [this, gen, id]() {
        if (gen != m_generation) return;
        const int row = indexOf(id);
        if (row >= 0) complete(row);
    };
    // Varios canales: el cue termina cuando terminan todos. La ficha inicial
    // evita terminar antes de tiempo si un canal acaba en el acto.
    auto pending = std::make_shared<int>(1);
    const auto finishOne = [pending, done]() {
        if (--*pending == 0) done();
    };
    const auto watchEnd = [this, pending, finishOne](AudioChannel* ch) {
        ++*pending;
        m_watches.append(connectOnce(ch, &AudioChannel::isPlayingChanged, this, [ch, finishOne]() {
            if (ch->isPlaying() || ch->isPaused()) return false;
            finishOne();
            return true;
        }));
    };

    switch (cue.action) {
    case ActionPlay:
        for (int id : channelsOf(cue)) {
            AudioChannel* ch = m_engine->channelAt(id);
            if (!ch || !ch->hasTrack()) continue;
            if (cue.useLevel) ch->setVolume(dsp::dbToGain(static_cast<float>(cue.targetDb)));
            ch->play();
            // Termina cuando la pista acaba (en bucle, nunca).
            if (!ch->loop()) watchEnd(ch);
        }
        break;
    case ActionFadeIn:
    case ActionFadeTo:
    case ActionFadeOut:
        for (int id : channelsOf(cue)) {
            AudioChannel* ch = m_engine->channelAt(id);
            if (!ch || !ch->hasTrack()) continue;
            const bool out = cue.action == ActionFadeOut;
            const float target = out ? 0.0f : dsp::dbToGain(static_cast<float>(cue.targetDb));
            // Un fade in siempre sube desde silencio, aunque el canal ya sonara.
            if (cue.action == ActionFadeIn) {
                ch->cancelFade();
                ch->setVolume(0.0f);
                if (!ch->isPlaying()) ch->play();
            }
            // Un fade in arranca una pista: como «Reproducir», el cue termina cuando
            // la pista acaba (en bucle, al acabar el fundido). «Fundir a» y «Fade out»
            // terminan con el fundido.
            const bool untilTrackEnd = cue.action == ActionFadeIn && !ch->loop();
            if (!untilTrackEnd) ++*pending;
            m_watches.append(connectOnce(ch, &AudioChannel::fadeFinished, this,
                                         [ch, out, untilTrackEnd, finishOne](bool) {
                                             if (out) ch->stop();
                                             if (!untilTrackEnd) finishOne();
                                             return true;
                                         }));
            if (untilTrackEnd) watchEnd(ch);
            ch->fadeTo(target, cue.seconds, cue.curve, out,
                       out ? AudioChannel::FadeOut : AudioChannel::FadeIn);
        }
        break;
    case ActionStop:
        for (int id : channelsOf(cue))
            if (AudioChannel* ch = m_engine->channelAt(id)) ch->stop();
        break;
    case ActionPause:
        for (int id : channelsOf(cue))
            if (AudioChannel* ch = m_engine->channelAt(id)) ch->pause();
        break;
    case ActionPreset: m_presets->selectPreset(cue.preset); break;
    case ActionFlow:
        if (m_flows && !cue.flowId.isEmpty()) {
            m_flows->runFlow(cue.flowId);
            if (m_flows->running()) {
                ++*pending;
                m_watches.append(
                    connectOnce(m_flows, &FlowManager::runningChanged, this, [this, finishOne]() {
                        if (m_flows->running()) return false;
                        finishOne();
                        return true;
                    }));
            }
        }
        break;
    case ActionStopAll:
        if (cue.fadeAll && cue.seconds > 0.0) {
            // Fundido a silencio de todo lo que suena; lo pausado se para ya.
            for (int i = 0; i < m_engine->channelCount(); ++i) {
                AudioChannel* ch = m_engine->channelAt(i);
                if (!ch) continue;
                if (!ch->isPlaying()) {
                    if (ch->isPaused()) ch->stop();
                    continue;
                }
                ++*pending;
                m_watches.append(
                    connectOnce(ch, &AudioChannel::fadeFinished, this, [ch, finishOne](bool) {
                        ch->stop();
                        finishOne();
                        return true;
                    }));
                ch->fadeTo(0.0f, cue.seconds, cue.curve, true, AudioChannel::FadeOut);
            }
        } else {
            m_engine->stopAll();
        }
        break;
    default: break;
    }

    if (gen != m_generation) return; // la acción ha cancelado la lista (pánico)
    const bool waitForEnd = --*pending > 0;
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

// --- Ensayo ---

bool CueList::rehearseFrom(int index)
{
    if (index < 0 || index > m_cues.size()) return false;

    // 1 · Recorrido en seco hasta el cue anterior: qué preset hay y qué canales
    // suenan (y a qué nivel, si un fundido lo cambió). No se sabe cuánto tiempo
    // pasó entre GO y GO, así que lo que suena se considera sonando hasta que
    // un cue lo para; las pistas vuelven a empezar desde su inicio.
    struct State
    {
        bool sounding { false };
        bool paused { false };
        double gain { -1.0 }; // −1: el nivel del preset
    };
    const int channels = m_engine->channelCount();
    QList<State> state(channels);
    int preset = m_presets->activePreset();
    int skippedFlows = 0;
    const auto path = [this](int p, int ch) {
        return m_presets->channelInfo(p, ch).value(QStringLiteral("filePath")).toString();
    };

    for (int i = 0; i < index; ++i) {
        const Cue& c = m_cues.at(i);
        switch (c.action) {
        case ActionPreset: {
            if (c.preset == preset) break;
            // Como al cambiar de preset: sigue sonando el canal que conserva la
            // pista; el resto se suelta. El nivel pasa a ser el del preset.
            for (int ch = 0; ch < channels; ++ch) {
                const QString before = path(preset, ch);
                const bool same = !before.isEmpty() && before == path(c.preset, ch);
                if (!same) state[ch] = State {};
                state[ch].gain = -1.0;
            }
            preset = c.preset;
            break;
        }
        case ActionStopAll:
            for (State& st : state) {
                if (c.fadeAll && st.sounding) st.gain = 0.0; // el fundido deja el fader abajo
                st.sounding = false;
                st.paused = false;
            }
            break;
        case ActionFlow: ++skippedFlows; break;
        default:
            for (int ch : channelsOf(c)) {
                if (ch < 0 || ch >= channels) continue;
                State& st = state[ch];
                switch (c.action) {
                case ActionPlay:
                    st.sounding = true;
                    st.paused = false;
                    if (c.useLevel) st.gain = dsp::dbToGain(static_cast<float>(c.targetDb));
                    break;
                case ActionFadeIn:
                    st.sounding = true;
                    st.paused = false;
                    st.gain = dsp::dbToGain(static_cast<float>(c.targetDb));
                    break;
                case ActionFadeTo:
                    if (st.sounding) st.gain = dsp::dbToGain(static_cast<float>(c.targetDb));
                    break;
                case ActionFadeOut:
                    if (st.sounding || st.paused) st.gain = 0.0;
                    st.sounding = false;
                    st.paused = false;
                    break;
                case ActionStop:
                    st.sounding = false;
                    st.paused = false;
                    break;
                case ActionPause:
                    if (st.sounding) st.paused = true;
                    st.sounding = false;
                    break;
                default: break;
                }
            }
            break;
        }
    }

    // 2 · Aplicarlo: silencio, preset y canales.
    cancel();
    if (m_flows) m_flows->stopFlow();
    m_engine->stopAll();
    if (preset != m_presets->activePreset()) m_presets->selectPreset(preset);

    int sounding = 0;
    for (int ch = 0; ch < channels; ++ch) {
        AudioChannel* channel = m_engine->channelAt(ch);
        const State& st = state.at(ch);
        if (!channel) continue;
        if (st.gain >= 0.0) {
            channel->setVolume(static_cast<float>(st.gain));
        } else if ((st.sounding || st.paused) && channel->volume() < k_RehearsalSilentGain) {
            // Nivel del preset, pero el fader se quedó abajo (un fundido de una
            // pasada anterior): se usa el nivel guardado del preset.
            const double stored = m_presets->storedVolume(preset, ch);
            if (stored > 0.0) channel->setVolume(static_cast<float>(stored));
        }
        if (!channel->hasTrack() || (!st.sounding && !st.paused)) continue;
        channel->play();
        if (st.paused) {
            channel->pause();
        } else {
            ++sounding;
        }
    }
    m_standby = -1; // fuerza la notificación aunque sea el mismo índice
    setStandby(index);

    m_rehearsal = { index, sounding, skippedFlows };
    qCInfo(lcCues) << "rehearsal from" << index << "sounding" << sounding << "skipped flows"
                   << skippedFlows;
    emit rehearsalStarted(index, sounding, skippedFlows);
    return true;
}

CueList::Rehearsal CueList::lastRehearsal() const { return m_rehearsal; }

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
