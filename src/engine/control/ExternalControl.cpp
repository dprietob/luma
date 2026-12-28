// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "control/ExternalControl.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "control/ControlCommands.h"
#include "control/MidiInput.h"
#include "control/OscCodec.h"
#include "cues/CueList.h"
#include "dsp/FaderLaw.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QSettings>
#include <QTime>
#include <QTimer>
#include <QUdpSocket>

#include <cmath>

namespace {

constexpr int k_MonitorSize = 40;
constexpr int k_MonitorDelayMs = 100;
constexpr int k_FeedbackIntervalMs = 100;
// Distancia (en recorrido del fader, 0–1) a la que un fader MIDI «recoge» el
// valor actual, y a partir de la cual se entiende que otro lo ha movido.
constexpr double k_PickupWindow = 0.02;
constexpr int k_CcThreshold = 64;

const QString k_Group = QStringLiteral("externalControl/");

enum BindingKind : int { KindNote = 0, KindCc, KindProgram };

QString noteName(int note)
{
    static const char* const names[] = { "C",  "C#", "D",  "D#", "E",  "F",
                                         "F#", "G",  "G#", "A",  "A#", "B" };
    return QStringLiteral("%1%2").arg(QLatin1String(names[note % 12])).arg(note / 12 - 1);
}

// Valor de un argumento OSC como número (int, float, bool o texto numérico).
bool numberArg(const QVariantList& args, int i, double* out)
{
    if (i >= args.size()) return false;
    const QVariant& v = args.at(i);
    if (v.typeId() == QMetaType::Bool) {
        *out = v.toBool() ? 1.0 : 0.0;
        return true;
    }
    bool ok = false;
    *out = v.toDouble(&ok);
    return ok && std::isfinite(*out);
}

// Botones de TouchOSC y de muchas mesas: envían 1 al pulsar y 0 al soltar.
// Las acciones de disparo solo actúan al pulsar.
bool isRelease(const QVariantList& args)
{
    double v = 1.0;
    return numberArg(args, 0, &v) && v == 0.0;
}

QString argsText(const QVariantList& args)
{
    QStringList parts;
    for (const QVariant& a : args) {
        if (!a.isValid())
            parts << QStringLiteral("nil");
        else if (a.typeId() == QMetaType::QString)
            parts << QStringLiteral("\"%1\"").arg(a.toString());
        else if (a.typeId() == QMetaType::QByteArray)
            parts << QStringLiteral("<%1 bytes>").arg(a.toByteArray().size());
        else
            parts << a.toString();
    }
    return parts.join(QLatin1Char(' '));
}

} // namespace

ExternalControl::ExternalControl(ControlCommands* commands, AudioEngine* engine,
                                 PresetManager* presets, CueList* cues, QSettings* settings,
                                 QObject* parent)
    : QObject(parent)
    , m_cmd(commands)
    , m_engine(engine)
    , m_presets(presets)
    , m_cues(cues)
    , m_settings(settings)
    , m_midi(std::make_unique<MidiInput>())
{
    m_feedbackTimer = new QTimer(this);
    m_feedbackTimer->setInterval(k_FeedbackIntervalMs);
    connect(m_feedbackTimer, &QTimer::timeout, this, &ExternalControl::sendFeedback);

    m_monitorTimer = new QTimer(this);
    m_monitorTimer->setSingleShot(true);
    m_monitorTimer->setInterval(k_MonitorDelayMs);
    connect(m_monitorTimer, &QTimer::timeout, this, &ExternalControl::monitorChanged);

    connect(m_midi.get(), &MidiInput::received, this, &ExternalControl::onMidiReceived);
    connect(m_midi.get(), &MidiInput::sourcesChanged, this, &ExternalControl::midiStatusChanged);
    connect(m_midi.get(), &MidiInput::connectionChanged, this, &ExternalControl::midiStatusChanged);

    // Tras cambiar de preset los faders del motor saltan: los MIDI deben
    // volver a recoger el valor antes de actuar.
    if (m_presets) {
        connect(m_presets, &PresetManager::activePresetChanged, this,
                [this]() { m_pickup.clear(); });
    }

    loadSettings();
}

ExternalControl::~ExternalControl() = default;

void ExternalControl::start()
{
    m_started = true;
    openOsc();
    openMidi();
}

// --- Configuración --------------------------------------------------------

void ExternalControl::loadSettings()
{
    if (!m_settings) return;
    m_oscEnabled = m_settings->value(k_Group + QStringLiteral("oscEnabled"), false).toBool();
    m_oscPort = m_settings->value(k_Group + QStringLiteral("oscPort"), 8000).toInt();
    m_feedbackEnabled =
        m_settings->value(k_Group + QStringLiteral("feedbackEnabled"), false).toBool();
    m_feedbackHost = m_settings->value(k_Group + QStringLiteral("feedbackHost")).toString();
    m_feedbackPort = m_settings->value(k_Group + QStringLiteral("feedbackPort"), 9000).toInt();
    m_midiEnabled = m_settings->value(k_Group + QStringLiteral("midiEnabled"), false).toBool();
    m_midiSource = m_settings->value(k_Group + QStringLiteral("midiSource")).toString();
    const QJsonArray list =
        QJsonDocument::fromJson(
            m_settings->value(k_Group + QStringLiteral("midiBindings")).toByteArray())
            .array();
    for (const auto& item : list) m_bindings.append(bindingFromMap(item.toObject().toVariantMap()));
}

void ExternalControl::writeSetting(const QString& key, const QVariant& value)
{
    if (m_settings) m_settings->setValue(k_Group + key, value);
}

void ExternalControl::saveBindings()
{
    QJsonArray list;
    for (const Binding& b : std::as_const(m_bindings))
        list.append(QJsonObject::fromVariantMap(bindingToMap(b)));
    writeSetting(QStringLiteral("midiBindings"),
                 QJsonDocument(list).toJson(QJsonDocument::Compact));
}

bool ExternalControl::oscEnabled() const { return m_oscEnabled; }

void ExternalControl::setOscEnabled(bool enabled)
{
    if (enabled == m_oscEnabled) return;
    m_oscEnabled = enabled;
    writeSetting(QStringLiteral("oscEnabled"), enabled);
    emit oscSettingsChanged();
    if (m_started) openOsc();
}

int ExternalControl::oscPort() const { return m_oscPort; }

void ExternalControl::setOscPort(int port)
{
    port = std::clamp(port, 0, 65535);
    if (port == m_oscPort) return;
    m_oscPort = port;
    writeSetting(QStringLiteral("oscPort"), port);
    emit oscSettingsChanged();
    if (m_started) openOsc();
}

bool ExternalControl::oscListening() const
{
    return m_socket && m_socket->state() == QAbstractSocket::BoundState;
}

QString ExternalControl::oscError() const { return m_oscError; }

bool ExternalControl::feedbackEnabled() const { return m_feedbackEnabled; }

void ExternalControl::setFeedbackEnabled(bool enabled)
{
    if (enabled == m_feedbackEnabled) return;
    m_feedbackEnabled = enabled;
    m_sentState.clear();
    writeSetting(QStringLiteral("feedbackEnabled"), enabled);
    emit oscSettingsChanged();
}

QString ExternalControl::feedbackHost() const { return m_feedbackHost; }

void ExternalControl::setFeedbackHost(const QString& host)
{
    const QString trimmed = host.trimmed();
    if (trimmed == m_feedbackHost) return;
    m_feedbackHost = trimmed;
    m_sentState.clear();
    writeSetting(QStringLiteral("feedbackHost"), trimmed);
    emit oscSettingsChanged();
}

int ExternalControl::feedbackPort() const { return m_feedbackPort; }

void ExternalControl::setFeedbackPort(int port)
{
    port = std::clamp(port, 1, 65535);
    if (port == m_feedbackPort) return;
    m_feedbackPort = port;
    m_sentState.clear();
    writeSetting(QStringLiteral("feedbackPort"), port);
    emit oscSettingsChanged();
}

bool ExternalControl::midiSupported() const { return MidiInput::supported(); }
bool ExternalControl::midiEnabled() const { return m_midiEnabled; }

void ExternalControl::setMidiEnabled(bool enabled)
{
    if (enabled == m_midiEnabled) return;
    m_midiEnabled = enabled;
    writeSetting(QStringLiteral("midiEnabled"), enabled);
    emit midiSettingsChanged();
    if (m_started) openMidi();
}

QString ExternalControl::midiSource() const { return m_midiSource; }

void ExternalControl::setMidiSource(const QString& source)
{
    if (source == m_midiSource) return;
    m_midiSource = source;
    writeSetting(QStringLiteral("midiSource"), source);
    m_midi->setSource(source);
    emit midiSettingsChanged();
    emit midiStatusChanged();
}

QStringList ExternalControl::midiSources() const { return m_midi->sources(); }
bool ExternalControl::midiOpen() const { return m_midi->isOpen(); }
int ExternalControl::midiConnected() const { return m_midi->connectedCount(); }
QString ExternalControl::midiError() const { return m_midiEnabled ? m_midi->error() : QString(); }

QVariantList ExternalControl::midiBindings() const
{
    QVariantList out;
    for (const Binding& b : m_bindings) out.append(bindingToMap(b));
    return out;
}

int ExternalControl::learning() const { return m_learning; }
QVariantList ExternalControl::monitor() const { return m_monitor; }

QVariantList ExternalControl::actions() const
{
    struct Def
    {
        const char* id;
        QString label;
        const char* target;
        bool continuous;
    };
    const QList<Def> defs {
        { "go", tr("GO"), "none", false },
        { "back", tr("Back to the previous cue"), "none", false },
        { "cueGo", tr("GO from cue"), "cue", false },
        { "cancelCues", tr("Cancel pending cues"), "none", false },
        { "preset", tr("Select preset"), "preset", false },
        { "stopAll", tr("Stop all"), "none", false },
        { "panic", tr("Panic"), "none", false },
        { "togglePlay", tr("Play / stop"), "channel", false },
        { "play", tr("Play"), "channel", false },
        { "pause", tr("Pause"), "channel", false },
        { "stop", tr("Stop"), "channel", false },
        { "fadeIn", tr("Fade in"), "channel", false },
        { "fadeOut", tr("Fade out"), "channel", false },
        { "toggleMute", tr("Mute"), "channel", false },
        { "toggleSolo", tr("Solo"), "channel", false },
        { "togglePfl", tr("PFL"), "channel", false },
        { "volume", tr("Channel volume (fader)"), "channel", true },
        { "masterVolume", tr("Master volume (fader)"), "none", true },
        { "selectNext", tr("Select next channel"), "none", false },
        { "selectPrevious", tr("Select previous channel"), "none", false },
    };
    QVariantList out;
    for (const Def& d : defs) {
        out.append(QVariantMap { { QStringLiteral("id"), QString::fromLatin1(d.id) },
                                 { QStringLiteral("label"), d.label },
                                 { QStringLiteral("target"), QString::fromLatin1(d.target) },
                                 { QStringLiteral("continuous"), d.continuous } });
    }
    return out;
}

bool ExternalControl::isContinuous(const QString& action) const
{
    return action == QLatin1String("volume") || action == QLatin1String("masterVolume");
}

QStringList ExternalControl::localAddresses() const
{
    QStringList out;
    for (const QHostAddress& a : QNetworkInterface::allAddresses()) {
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback())
            out.append(a.toString());
    }
    return out;
}

QString ExternalControl::describeTrigger(const QVariantMap& map) const
{
    const Binding b = bindingFromMap(map);
    const QString channel = b.channel == 0 ? tr("any channel") : tr("channel %1").arg(b.channel);
    switch (b.kind) {
    case KindCc: return tr("CC %1 · %2").arg(b.number).arg(channel);
    case KindProgram: return tr("Program %1 · %2").arg(b.number).arg(channel);
    default: return tr("Note %1 (%2) · %3").arg(b.number).arg(noteName(b.number), channel);
    }
}

// --- Asignaciones MIDI -----------------------------------------------------

ExternalControl::Binding ExternalControl::bindingFromMap(const QVariantMap& map)
{
    Binding b;
    const QString kind = map.value(QStringLiteral("kind")).toString();
    b.kind = kind == QLatin1String("cc")        ? KindCc
             : kind == QLatin1String("program") ? KindProgram
                                                : KindNote;
    b.channel = std::clamp(map.value(QStringLiteral("channel"), 0).toInt(), 0, 16);
    b.number = std::clamp(map.value(QStringLiteral("number"), 0).toInt(), 0, 127);
    b.action = map.value(QStringLiteral("action"), QStringLiteral("go")).toString();
    b.target = std::max(0, map.value(QStringLiteral("target"), 1).toInt());
    return b;
}

QVariantMap ExternalControl::bindingToMap(const Binding& b)
{
    static const char* const kinds[] = { "note", "cc", "program" };
    return { { QStringLiteral("kind"), QString::fromLatin1(kinds[b.kind]) },
             { QStringLiteral("channel"), b.channel },
             { QStringLiteral("number"), b.number },
             { QStringLiteral("action"), b.action },
             { QStringLiteral("target"), b.target } };
}

int ExternalControl::addMidiBinding(const QVariantMap& binding)
{
    m_bindings.append(bindingFromMap(binding));
    m_pickup.clear();
    saveBindings();
    emit midiBindingsChanged();
    return static_cast<int>(m_bindings.size()) - 1;
}

bool ExternalControl::setMidiBinding(int index, const QVariantMap& binding)
{
    if (index < 0 || index >= m_bindings.size()) return false;
    QVariantMap merged = bindingToMap(m_bindings.at(index));
    for (auto it = binding.cbegin(); it != binding.cend(); ++it)
        merged.insert(it.key(), it.value());
    m_bindings[index] = bindingFromMap(merged);
    m_pickup.remove(index);
    saveBindings();
    emit midiBindingsChanged();
    return true;
}

bool ExternalControl::removeMidiBinding(int index)
{
    if (index < 0 || index >= m_bindings.size()) return false;
    m_bindings.removeAt(index);
    m_pickup.clear();
    if (m_learning == index) {
        m_learning = -1;
        emit learningChanged();
    } else if (m_learning > index) {
        --m_learning;
        emit learningChanged();
    }
    saveBindings();
    emit midiBindingsChanged();
    return true;
}

void ExternalControl::clearMidiBindings()
{
    m_bindings.clear();
    m_pickup.clear();
    cancelLearn();
    saveBindings();
    emit midiBindingsChanged();
}

bool ExternalControl::learnMidi(int index)
{
    if (index < 0 || index >= m_bindings.size()) return false;
    m_learning = index;
    emit learningChanged();
    return true;
}

void ExternalControl::cancelLearn()
{
    if (m_learning < 0) return;
    m_learning = -1;
    emit learningChanged();
}

void ExternalControl::refreshMidiSources() { m_midi->refresh(); }

void ExternalControl::clearMonitor()
{
    m_monitor.clear();
    emit monitorChanged();
}

void ExternalControl::log(const QString& source, const QString& text, bool handled)
{
    m_monitor.prepend(QVariantMap {
        { QStringLiteral("time"), QTime::currentTime().toString(QStringLiteral("HH:mm:ss")) },
        { QStringLiteral("source"), source },
        { QStringLiteral("text"), text },
        { QStringLiteral("handled"), handled } });
    while (m_monitor.size() > k_MonitorSize) m_monitor.removeLast();
    if (!m_monitorTimer->isActive()) m_monitorTimer->start();
}

// --- OSC ----------------------------------------------------------------------

void ExternalControl::openOsc()
{
    if (m_socket) {
        m_socket->close();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_feedbackTimer->stop();
    m_oscError.clear();
    if (m_oscEnabled) {
        m_socket = new QUdpSocket(this);
        if (m_socket->bind(QHostAddress::Any, static_cast<quint16>(m_oscPort))) {
            connect(m_socket, &QUdpSocket::readyRead, this, &ExternalControl::readDatagrams);
            m_sentState.clear();
            m_feedbackTimer->start();
        } else {
            m_oscError =
                tr("Could not listen on port %1: %2").arg(m_oscPort).arg(m_socket->errorString());
            m_socket->deleteLater();
            m_socket = nullptr;
        }
    }
    emit oscStatusChanged();
}

void ExternalControl::readDatagrams()
{
    while (m_socket && m_socket->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_socket->receiveDatagram();
        bool ok = true;
        const QList<osc::Message> messages = osc::decode(datagram.data(), &ok);
        for (const osc::Message& m : messages)
            handleOsc(m.address, m.args, datagram.senderAddress(),
                      static_cast<quint16>(datagram.senderPort()));
        if (!ok) log(QStringLiteral("OSC"), tr("Malformed packet ignored"), false);
    }
}

bool ExternalControl::handleOsc(const QString& address, const QVariantList& args,
                                const QHostAddress& sender, quint16 senderPort)
{
    if (!sender.isNull() && sender != m_lastSender) {
        m_lastSender = sender;
        if (m_feedbackHost.isEmpty()) m_sentState.clear(); // destino nuevo: estado completo
    }
    const QString text = args.isEmpty() ? address : address + QLatin1Char(' ') + argsText(args);
    const QStringList p = osc::addressParts(address);
    const auto finish = [&](bool handled) {
        log(QStringLiteral("OSC"), text, handled);
        return handled;
    };
    if (p.size() < 2 || p.at(0) != QLatin1String("luma")) return finish(false);

    const QString& head = p.at(1);
    const bool release = isRelease(args);
    double num = 0.0;

    if (p.size() == 2) {
        if (head == QLatin1String("ping")) {
            if (m_socket && !sender.isNull())
                m_socket->writeDatagram(osc::encode(QStringLiteral("/luma/pong")), sender,
                                        senderPort);
            return finish(true);
        }
        if (head == QLatin1String("refresh")) {
            sendFullState();
            return finish(true);
        }
        if (release) return finish(true);
        if (head == QLatin1String("go")) return finish(m_cmd->go());
        if (head == QLatin1String("back")) return finish(m_cmd->back());
        if (head == QLatin1String("stop")) return finish(m_cmd->stopAll());
        if (head == QLatin1String("panic")) return finish(m_cmd->panic());
        if (head == QLatin1String("cancel")) return finish(m_cmd->cancelCues());
        return finish(false);
    }

    bool numberOk = false;
    const int n = p.at(2).toInt(&numberOk);

    if (head == QLatin1String("cue") && numberOk) {
        const int index = n - 1;
        if (!m_cues || index < 0 || index >= m_cues->count()) return finish(false);
        const QString verb = p.size() > 3 ? p.at(3) : QStringLiteral("standby");
        if (release) return finish(true);
        if (verb == QLatin1String("go")) return finish(m_cmd->setCueStandby(index) && m_cmd->go());
        if (verb == QLatin1String("standby")) return finish(m_cmd->setCueStandby(index));
        return finish(false);
    }

    if (head == QLatin1String("preset") && numberOk && p.size() == 3) {
        if (release) return finish(true);
        return finish(m_cmd->selectPreset(n - 1));
    }

    if (head == QLatin1String("master") && p.size() == 3) {
        if (p.at(2) == QLatin1String("volume") && numberArg(args, 0, &num))
            return finish(m_cmd->setMasterVolumeDb(num));
        if (p.at(2) == QLatin1String("fader") && numberArg(args, 0, &num))
            return finish(m_cmd->setMasterVolume(dsp::fader::gainForPosition(num)));
        return finish(false);
    }

    if (head == QLatin1String("channel")) {
        if (p.size() == 3 && !numberOk) {
            if (release) return finish(true);
            if (p.at(2) == QLatin1String("next")) return finish(m_cmd->selectNextChannel());
            if (p.at(2) == QLatin1String("previous")) return finish(m_cmd->selectPreviousChannel());
            return finish(false);
        }
        if (!numberOk || p.size() != 4) return finish(false);
        const int ch = n - 1;
        const QString& verb = p.at(3);
        // Interruptores: sin argumento alternan; con 1/0 fijan el estado.
        const auto toggle = [&](bool (ControlCommands::*set)(int, bool),
                                bool (ControlCommands::*flip)(int)) {
            if (args.isEmpty()) return (m_cmd->*flip)(ch);
            return numberArg(args, 0, &num) && (m_cmd->*set)(ch, num != 0.0);
        };
        if (verb == QLatin1String("mute"))
            return finish(toggle(&ControlCommands::mute, &ControlCommands::toggleMute));
        if (verb == QLatin1String("solo"))
            return finish(toggle(&ControlCommands::solo, &ControlCommands::toggleSolo));
        if (verb == QLatin1String("pfl"))
            return finish(toggle(&ControlCommands::pfl, &ControlCommands::togglePfl));
        if (verb == QLatin1String("volume"))
            return finish(numberArg(args, 0, &num) && m_cmd->setVolumeDb(ch, num));
        if (verb == QLatin1String("fader"))
            return finish(numberArg(args, 0, &num) &&
                          m_cmd->setVolume(ch, dsp::fader::gainForPosition(num)));
        if (release) return finish(true);
        if (verb == QLatin1String("play")) return finish(m_cmd->play(ch));
        if (verb == QLatin1String("pause")) return finish(m_cmd->pause(ch));
        if (verb == QLatin1String("stop")) return finish(m_cmd->stop(ch));
        if (verb == QLatin1String("toggle")) return finish(m_cmd->togglePlay(ch));
        if (verb == QLatin1String("fadein")) return finish(m_cmd->fadeIn(ch));
        if (verb == QLatin1String("fadeout")) return finish(m_cmd->fadeOut(ch));
        if (verb == QLatin1String("select")) return finish(m_cmd->selectChannel(ch));
        return finish(false);
    }
    return finish(false);
}

// --- Respuesta de estado por OSC --------------------------------------------

QHash<QString, QVariantList> ExternalControl::stateSnapshot() const
{
    QHash<QString, QVariantList> s;
    if (m_cues) {
        const int standby = m_cues->standby();
        const bool valid = standby >= 0 && standby < m_cues->count();
        s.insert(QStringLiteral("/luma/standby"),
                 { valid ? standby + 1 : 0, valid ? m_cues->cueAt(standby).name : QString() });
    }
    if (m_presets) {
        const int active = m_presets->activePreset();
        s.insert(QStringLiteral("/luma/preset"), { active + 1, m_presets->presetName(active) });
    }
    if (m_engine) {
        for (int id = 0; id < m_engine->channelCount(); ++id) {
            const AudioChannel* ch = m_engine->channelAt(id);
            if (!ch) continue;
            const QString base = QStringLiteral("/luma/channel/%1/").arg(id + 1);
            s.insert(base + QStringLiteral("name"), { ch->name() });
            s.insert(base + QStringLiteral("playing"), { ch->isPlaying() ? 1 : 0 });
            // Redondeado: los fundidos no deben inundar la red con cambios mínimos.
            const double pos =
                std::round(dsp::fader::positionForGain(ch->volume()) * 1000.0) / 1000.0;
            s.insert(base + QStringLiteral("fader"), { pos });
        }
        if (const MasterBus* master = m_engine->masterBus()) {
            const double pos =
                std::round(dsp::fader::positionForGain(master->channelMasterVolume()) * 1000.0) /
                1000.0;
            s.insert(QStringLiteral("/luma/master/fader"), { pos });
        }
    }
    return s;
}

void ExternalControl::sendFullState()
{
    m_sentState.clear();
    sendFeedback();
}

void ExternalControl::send(const QString& address, const QVariantList& args)
{
    QHostAddress host;
    if (!m_feedbackHost.isEmpty()) {
        host = m_feedbackHost.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
                   ? QHostAddress(QHostAddress::LocalHost)
                   : QHostAddress(m_feedbackHost);
    } else {
        host = m_lastSender;
    }
    if (!m_socket || host.isNull()) return;
    m_socket->writeDatagram(osc::encode(address, args), host, static_cast<quint16>(m_feedbackPort));
    emit feedbackSent(address, args);
}

void ExternalControl::sendFeedback()
{
    if (!m_feedbackEnabled || !m_socket) return;
    if (m_feedbackHost.isEmpty() && m_lastSender.isNull()) return;
    const QHash<QString, QVariantList> state = stateSnapshot();
    for (auto it = state.cbegin(); it != state.cend(); ++it) {
        if (m_sentState.value(it.key()) == it.value()) continue;
        send(it.key(), it.value());
        m_sentState.insert(it.key(), it.value());
    }
}

// --- MIDI ---------------------------------------------------------------------

void ExternalControl::openMidi()
{
    if (m_midiEnabled) {
        m_midi->setSource(m_midiSource);
        m_midi->open();
    } else {
        m_midi->close();
        cancelLearn();
    }
    emit midiStatusChanged();
}

void ExternalControl::onMidiReceived(int kind, int channel, int number, int value)
{
    handleMidi(kind, channel, number, value);
}

int ExternalControl::resolveChannel(int target) const
{
    return target > 0 ? target - 1 : m_cmd->selectedChannel();
}

bool ExternalControl::trigger(const QString& a, int target)
{
    if (a == QLatin1String("go")) return m_cmd->go();
    if (a == QLatin1String("back")) return m_cmd->back();
    if (a == QLatin1String("cancelCues")) return m_cmd->cancelCues();
    if (a == QLatin1String("stopAll")) return m_cmd->stopAll();
    if (a == QLatin1String("panic")) return m_cmd->panic();
    if (a == QLatin1String("selectNext")) return m_cmd->selectNextChannel();
    if (a == QLatin1String("selectPrevious")) return m_cmd->selectPreviousChannel();
    if (a == QLatin1String("preset")) return m_cmd->selectPreset(target - 1);
    if (a == QLatin1String("cueGo")) {
        if (!m_cues || target < 1 || target > m_cues->count()) return false;
        return m_cmd->setCueStandby(target - 1) && m_cmd->go();
    }
    const int ch = resolveChannel(target);
    if (ch < 0) return false;
    if (a == QLatin1String("play")) return m_cmd->play(ch);
    if (a == QLatin1String("pause")) return m_cmd->pause(ch);
    if (a == QLatin1String("stop")) return m_cmd->stop(ch);
    if (a == QLatin1String("togglePlay")) return m_cmd->togglePlay(ch);
    if (a == QLatin1String("fadeIn")) return m_cmd->fadeIn(ch);
    if (a == QLatin1String("fadeOut")) return m_cmd->fadeOut(ch);
    if (a == QLatin1String("toggleMute")) return m_cmd->toggleMute(ch);
    if (a == QLatin1String("toggleSolo")) return m_cmd->toggleSolo(ch);
    if (a == QLatin1String("togglePfl")) return m_cmd->togglePfl(ch);
    return false;
}

bool ExternalControl::continuous(const Binding& b, int bindingIndex, int value)
{
    const bool master = b.action == QLatin1String("masterVolume");
    double current = 0.0;
    int ch = -1;
    if (master) {
        if (!m_engine || !m_engine->masterBus()) return false;
        current = dsp::fader::positionForGain(m_engine->masterBus()->channelMasterVolume());
    } else {
        ch = resolveChannel(b.target);
        const AudioChannel* channel = m_engine ? m_engine->channelAt(ch) : nullptr;
        if (!channel) return false;
        current = dsp::fader::positionForGain(channel->volume());
    }

    // Recogida: un fader físico sin motor no actúa hasta alcanzar el valor
    // actual, para que al tocarlo el volumen no salte.
    const double input = std::clamp(value / 127.0, 0.0, 1.0);
    Pickup& p = m_pickup[bindingIndex];
    if (p.engaged && std::abs(current - p.lastApplied) > k_PickupWindow) p.engaged = false;
    if (!p.engaged) {
        const bool near = std::abs(input - current) <= k_PickupWindow;
        const bool crossed =
            p.lastInput >= 0.0 && (p.lastInput - current) * (input - current) <= 0.0;
        p.engaged = near || crossed;
    }
    p.lastInput = input;
    if (!p.engaged) return true; // reconocido, a la espera de recoger

    const double gain = dsp::fader::gainForPosition(input);
    const bool ok = master ? m_cmd->setMasterVolume(gain) : m_cmd->setVolume(ch, gain);
    if (ok) {
        p.lastApplied =
            master ? dsp::fader::positionForGain(m_engine->masterBus()->channelMasterVolume())
                   : dsp::fader::positionForGain(m_engine->channelAt(ch)->volume());
    }
    return ok;
}

bool ExternalControl::handleMidi(int kind, int channel, int number, int value)
{
    QString text;
    switch (kind) {
    case MidiInput::NoteOn:
        text = tr("Note on %1 (%2) · ch %3 · %4")
                   .arg(number)
                   .arg(noteName(number))
                   .arg(channel)
                   .arg(value);
        break;
    case MidiInput::NoteOff:
        text = tr("Note off %1 (%2) · ch %3").arg(number).arg(noteName(number)).arg(channel);
        break;
    case MidiInput::ControlChange:
        text = tr("CC %1 · ch %2 · %3").arg(number).arg(channel).arg(value);
        break;
    case MidiInput::ProgramChange: text = tr("Program %1 · ch %2").arg(number).arg(channel); break;
    default: return false;
    }

    if (m_learning >= 0 && m_learning < m_bindings.size()) {
        if (kind == MidiInput::NoteOff) return false;
        Binding& b = m_bindings[m_learning];
        b.kind = kind == MidiInput::ControlChange   ? KindCc
                 : kind == MidiInput::ProgramChange ? KindProgram
                                                    : KindNote;
        b.channel = channel;
        b.number = number;
        m_pickup.remove(m_learning);
        m_learning = -1;
        saveBindings();
        emit midiBindingsChanged();
        emit learningChanged();
        log(QStringLiteral("MIDI"), tr("%1 → learned").arg(text), true);
        return true;
    }

    const int ccKey = (channel << 8) | number;
    const int previousCc = m_lastCc.value(ccKey, 0);
    bool matched = false;
    bool ok = false;
    for (int i = 0; i < m_bindings.size(); ++i) {
        const Binding& b = m_bindings.at(i);
        const bool kindMatches =
            (b.kind == KindNote && (kind == MidiInput::NoteOn || kind == MidiInput::NoteOff)) ||
            (b.kind == KindCc && kind == MidiInput::ControlChange) ||
            (b.kind == KindProgram && kind == MidiInput::ProgramChange);
        if (!kindMatches || b.number != number || (b.channel != 0 && b.channel != channel))
            continue;
        if (isContinuous(b.action)) {
            if (kind != MidiInput::ControlChange) continue;
            matched = true;
            ok = continuous(b, i, value) || ok;
            continue;
        }
        bool fire = false;
        if (kind == MidiInput::NoteOn || kind == MidiInput::ProgramChange)
            fire = true;
        else if (kind == MidiInput::ControlChange) // botón que envía CC: actúa al pulsar
            fire = previousCc < k_CcThreshold && value >= k_CcThreshold;
        matched = true;
        if (fire)
            ok = trigger(b.action, b.target) || ok;
        else if (kind != MidiInput::NoteOn)
            ok = true; // al soltar: reconocido, sin acción
    }
    if (kind == MidiInput::ControlChange) m_lastCc.insert(ccKey, value);
    // Las notas que se sueltan no se registran salvo que estén asignadas.
    if (kind != MidiInput::NoteOff || matched) log(QStringLiteral("MIDI"), text, matched && ok);
    return matched && ok;
}
