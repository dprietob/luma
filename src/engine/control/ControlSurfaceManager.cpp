// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ControlSurfaceManager.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ControlCommands.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "SurfaceFeedback.h"
#include "SurfaceProtocol.h"
#include "SurfaceTransport.h"
#include "cues/CueList.h"
#include "dsp/FaderLaw.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

Q_DECLARE_LOGGING_CATEGORY(lcSurface)

namespace {

constexpr char k_Group[] = "surface/";
constexpr int k_LearnAnalogDelta = 400;   // movimiento mínimo para aprender un potenciómetro
constexpr int k_CalibrationMinSpan = 800; // recorrido mínimo para aceptar una calibración
constexpr double k_PanDetent = 0.03;      // zona central del dial: panorama 0

QString strippedRole(const QString& role, const char* prefix, int* strip)
{
    const QLatin1String p(prefix);
    if (!role.startsWith(p)) return {};
    bool ok = false;
    const int n = role.mid(p.size()).toInt(&ok);
    if (!ok) return {};
    *strip = n;
    return p;
}

// Funciones de una tira y de la sección general, en el orden de la lista.
const char* const k_StripRoles[] = { "fader", "pan", "mute", "solo", "pfl", "play", "stop" };
const char* const k_GeneralRoles[] = { "master",     "setPrev", "setNext", "function", "presetPrev",
                                       "presetNext", "back",    "go",      "goPedal",  "panic" };

bool isAnalogRole(const QString& role)
{
    return role == QLatin1String("master") || role.startsWith(QLatin1String("fader")) ||
           (role.startsWith(QLatin1String("pan")) && !role.startsWith(QLatin1String("panic")));
}

} // namespace

ControlSurfaceManager::ControlSurfaceManager(SurfaceTransport* transport, ControlCommands* commands,
                                             AudioEngine* engine, PresetManager* presets,
                                             CueList* cues, QSettings* settings, QObject* parent)
    : QObject(parent)
    , m_transport(transport)
    , m_cmd(commands)
    , m_engine(engine)
    , m_presets(presets)
    , m_cues(cues)
    , m_settings(settings)
{
    Q_ASSERT(m_transport && m_cmd);
    m_map = defaultMap();
    loadSettings();

    m_feedback = new SurfaceFeedback(this, m_transport, m_cmd, m_engine, m_presets, m_cues, this);

    connect(m_transport, &SurfaceTransport::lineReceived, this, &ControlSurfaceManager::handleLine);
    connect(m_transport, &SurfaceTransport::openChanged, this, &ControlSurfaceManager::handleOpen);
    connect(m_transport, &SurfaceTransport::errorOccurred, this,
            [this](const QString& message) { setLastInput(message); });

    m_holdTimer = new QTimer(this);
    m_holdTimer->setSingleShot(true);
    connect(m_holdTimer, &QTimer::timeout, this, &ControlSurfaceManager::fireHold);

    m_aliveTimer = new QTimer(this);
    m_aliveTimer->setInterval(500);
    connect(m_aliveTimer, &QTimer::timeout, this, &ControlSurfaceManager::checkAlive);

    // Lo que obliga a recoger otra vez: otro preset u otros canales en la mesa.
    if (m_presets)
        connect(m_presets, &PresetManager::activePresetChanged, this,
                &ControlSurfaceManager::resetTakeover);
    if (m_engine) {
        connect(m_engine, &AudioEngine::channelsChanged, this, [this]() {
            if (m_set >= setCount()) showSet(setCount() - 1);
            resetTakeover();
            emit setChanged();
        });
        connect(m_engine, &AudioEngine::channelCountChanged, this, [this]() {
            if (m_set >= setCount()) showSet(setCount() - 1);
            emit setChanged();
        });
    }
}

ControlSurfaceManager::~ControlSurfaceManager()
{
    if (m_enabled) m_transport->stop();
}

void ControlSurfaceManager::start()
{
    refreshPorts();
    if (!m_enabled) return;
    m_transport->setPort(m_port);
    m_transport->start();
    setStatus(Searching);
}

// --- Configuración ---

void ControlSurfaceManager::loadSettings()
{
    if (!m_settings) return;
    const auto get = [this](const char* key, const QVariant& def) {
        return m_settings->value(QLatin1String(k_Group) + QLatin1String(key), def);
    };
    m_enabled = get("enabled", false).toBool();
    m_port = get("port", QString()).toString();
    m_presetHoldMs = std::clamp(get("presetHoldMs", k_DefaultPresetHoldMs).toInt(), 0, 10000);
    m_exitHoldMs = std::clamp(get("exitHoldMs", k_DefaultExitHoldMs).toInt(), 300, 10000);
    m_brightness = std::clamp(get("brightness", k_DefaultBrightness).toInt(), 0, 15);
    m_deadzone = std::clamp(get("deadzone", k_DefaultDeadzone).toInt(), 0, 200);

    const QJsonObject map =
        QJsonDocument::fromJson(get("map", QByteArray()).toByteArray()).object();
    if (!map.isEmpty()) {
        m_map.clear();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it)
            m_map.insert(it.key(), it.value().toString());
    }
    const QJsonObject cal =
        QJsonDocument::fromJson(get("calibration", QByteArray()).toByteArray()).object();
    for (auto it = cal.constBegin(); it != cal.constEnd(); ++it) {
        const QJsonObject o = it.value().toObject();
        m_calibration.insert(it.key().toInt(), { o.value(QStringLiteral("min")).toInt(0),
                                                 o.value(QStringLiteral("max")).toInt(4095) });
    }
}

void ControlSurfaceManager::writeSetting(const QString& key, const QVariant& value)
{
    if (m_settings) m_settings->setValue(QLatin1String(k_Group) + key, value);
}

void ControlSurfaceManager::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    writeSetting(QStringLiteral("enabled"), enabled);
    if (enabled) {
        m_transport->setPort(m_port);
        m_transport->start();
        setStatus(Searching);
    } else {
        m_transport->stop();
        m_feedback->stop();
        m_aliveTimer->stop();
        resetTakeover();
        setStatus(Disabled);
    }
    emit settingsChanged();
}

void ControlSurfaceManager::setPort(const QString& port)
{
    if (m_port == port) return;
    m_port = port;
    writeSetting(QStringLiteral("port"), port);
    m_transport->setPort(port);
    emit settingsChanged();
}

void ControlSurfaceManager::setPresetHoldMs(int ms)
{
    ms = std::clamp(ms, 0, 10000);
    if (ms == m_presetHoldMs) return;
    m_presetHoldMs = ms;
    writeSetting(QStringLiteral("presetHoldMs"), ms);
    emit settingsChanged();
}

void ControlSurfaceManager::setExitHoldMs(int ms)
{
    ms = std::clamp(ms, 300, 10000);
    if (ms == m_exitHoldMs) return;
    m_exitHoldMs = ms;
    writeSetting(QStringLiteral("exitHoldMs"), ms);
    emit settingsChanged();
}

void ControlSurfaceManager::setBrightness(int level)
{
    level = std::clamp(level, 0, 15);
    if (level == m_brightness) return;
    m_brightness = level;
    writeSetting(QStringLiteral("brightness"), level);
    if (m_status == Connected) m_feedback->setBrightness(level);
    emit settingsChanged();
}

void ControlSurfaceManager::setDeadzone(int steps)
{
    steps = std::clamp(steps, 0, 200);
    if (steps == m_deadzone) return;
    m_deadzone = steps;
    writeSetting(QStringLiteral("deadzone"), steps);
    emit settingsChanged();
}

void ControlSurfaceManager::refreshPorts()
{
    m_ports = m_transport->availablePorts();
    emit portsChanged();
}

// --- Estado ---

void ControlSurfaceManager::setStatus(int status)
{
    if (m_status == status) return;
    m_status = status;
    emit statusChanged();
}

QString ControlSurfaceManager::statusText() const
{
    switch (m_status) {
    case Disabled: return tr("Off");
    case Searching: return tr("Looking for the control surface…");
    case Opened: return tr("Port %1 open, waiting for the surface to say hello").arg(m_openPort);
    case Connected:
        return tr("Connected on %1 · protocol %2 · %n strip(s)", "", m_strips)
            .arg(m_openPort)
            .arg(surface::k_ProtocolVersion);
    case NoResponse: return tr("The surface on %1 is not responding").arg(m_openPort);
    case Incompatible:
        return tr("The surface on %1 uses another protocol version: update its firmware")
            .arg(m_openPort);
    default: return {};
    }
}

void ControlSurfaceManager::handleOpen(bool open, const QString& port)
{
    m_openPort = open ? port : QString();
    m_raw.clear();
    m_accepted.clear();
    resetTakeover();
    if (open) {
        m_lastData.start();
        m_aliveTimer->start();
        setStatus(Opened);
        qCInfo(lcSurface) << "surface port" << port << "open";
    } else {
        // El audio sigue tal cual: solo se olvidan posiciones y pulsaciones.
        m_feedback->stop();
        m_aliveTimer->stop();
        m_holdTimer->stop();
        m_hold = {};
        setStatus(m_enabled ? Searching : Disabled);
        qCInfo(lcSurface) << "surface disconnected";
    }
    emit statusChanged();
}

void ControlSurfaceManager::checkAlive()
{
    if (m_status != Connected && m_status != NoResponse && m_status != Opened) return;
    if (m_lastData.elapsed() > k_TimeoutMs) {
        if (m_status == Connected) {
            qCWarning(lcSurface) << "surface stopped responding";
            m_feedback->stop();
            resetTakeover();
            m_holdTimer->stop();
            m_hold = {};
        }
        if (m_status != Opened) setStatus(NoResponse);
    }
}

void ControlSurfaceManager::handleLine(const QByteArray& line)
{
    const surface::Incoming m = surface::parseIncoming(line);
    if (m.type == surface::Incoming::Invalid) {
        if (!line.trimmed().isEmpty()) qCDebug(lcSurface) << "ignored line:" << line.left(64);
        return;
    }
    m_lastData.start();

    switch (m.type) {
    case surface::Incoming::Hello:
        if (m.version != surface::k_ProtocolVersion) {
            qCWarning(lcSurface) << "surface protocol" << m.version << "not supported";
            setStatus(Incompatible);
            return;
        }
        m_strips = std::clamp(m.channels, 1, 64);
        m_raw.clear();
        m_accepted.clear();
        resetTakeover();
        m_transport->send(surface::welcome());
        setStatus(Connected);
        m_feedback->start(m_strips, m_brightness);
        emit statusChanged();
        qCInfo(lcSurface) << "surface connected:" << m_strips << "strips";
        return;
    case surface::Incoming::Heartbeat:
        if (m_status == NoResponse) {
            // Vuelve tras un corte sin reabrir el puerto: se repite el saludo.
            setStatus(Connected);
            resetTakeover();
            m_feedback->start(m_strips, m_brightness);
        }
        if (m_status == Connected) m_transport->send(surface::heartbeat());
        return;
    case surface::Incoming::Analog:
        if (m_status == Connected) onAnalog(m.id, m.value);
        return;
    case surface::Incoming::Button:
        if (m_status == Connected) onButton(m.id, m.value == 1);
        return;
    default: return;
    }
}

// --- Mapa de controles ---

QHash<QString, QString> ControlSurfaceManager::defaultMap()
{
    // Mux 1: faders 0–7 y master (8). Mux 2: diales 0–7. Mux 3–5: 48 pulsadores,
    // 5 por tira (M, S, PFL, PLAY, STOP) y los 8 generales. Pedal: id 80.
    QHash<QString, QString> map;
    for (int s = 0; s < surface::k_Strips; ++s) {
        map.insert(QStringLiteral("A%1").arg(surface::physicalId(1, s)),
                   QStringLiteral("fader%1").arg(s + 1));
        map.insert(QStringLiteral("A%1").arg(surface::physicalId(2, s)),
                   QStringLiteral("pan%1").arg(s + 1));
        const char* const buttons[] = { "mute", "solo", "pfl", "play", "stop" };
        for (int b = 0; b < 5; ++b)
            map.insert(QStringLiteral("B%1").arg(surface::physicalId(3, 0) + s * 5 + b),
                       QStringLiteral("%1%2").arg(QLatin1String(buttons[b])).arg(s + 1));
    }
    map.insert(QStringLiteral("A%1").arg(surface::physicalId(1, 8)), QStringLiteral("master"));
    const char* const general[] = { "setPrev",    "setNext", "function", "presetPrev",
                                    "presetNext", "back",    "go",       "panic" };
    for (int g = 0; g < 8; ++g)
        map.insert(QStringLiteral("B%1").arg(surface::physicalId(3, 0) + 40 + g),
                   QLatin1String(general[g]));
    map.insert(QStringLiteral("B%1").arg(surface::physicalId(6, 0)), QStringLiteral("goPedal"));
    return map;
}

QString ControlSurfaceManager::roleLabel(const QString& role) const
{
    int strip = 0;
    if (!strippedRole(role, "fader", &strip).isEmpty()) return tr("Fader %1").arg(strip);
    if (!strippedRole(role, "pan", &strip).isEmpty() && role != QLatin1String("panic"))
        return tr("Pan dial %1").arg(strip);
    if (!strippedRole(role, "mute", &strip).isEmpty()) return tr("M %1").arg(strip);
    if (!strippedRole(role, "solo", &strip).isEmpty()) return tr("S %1").arg(strip);
    if (!strippedRole(role, "pfl", &strip).isEmpty()) return tr("PFL %1").arg(strip);
    if (!strippedRole(role, "play", &strip).isEmpty()) return tr("PLAY %1").arg(strip);
    if (!strippedRole(role, "stop", &strip).isEmpty()) return tr("STOP %1").arg(strip);
    if (role == QLatin1String("master")) return tr("Master fader");
    if (role == QLatin1String("setPrev")) return tr("SET −");
    if (role == QLatin1String("setNext")) return tr("SET +");
    if (role == QLatin1String("function")) return tr("FUNCTION");
    if (role == QLatin1String("presetPrev")) return tr("PST −");
    if (role == QLatin1String("presetNext")) return tr("PST +");
    if (role == QLatin1String("back")) return tr("BACK");
    if (role == QLatin1String("go")) return tr("GO");
    if (role == QLatin1String("goPedal")) return tr("GO pedal");
    if (role == QLatin1String("panic")) return tr("PANIC");
    return role;
}

QVariantList ControlSurfaceManager::controls() const
{
    QHash<QString, QString> byRole;
    for (auto it = m_map.constBegin(); it != m_map.constEnd(); ++it)
        byRole.insert(it.value(), it.key());

    QVariantList list;
    const auto add = [&](const QString& role, const QString& group) {
        list.append(QVariantMap { { QStringLiteral("role"), role },
                                  { QStringLiteral("label"), roleLabel(role) },
                                  { QStringLiteral("group"), group },
                                  { QStringLiteral("physical"), byRole.value(role) },
                                  { QStringLiteral("analog"), isAnalogRole(role) } });
    };
    for (const char* g : k_GeneralRoles) add(QLatin1String(g), tr("General"));
    for (int s = 1; s <= surface::k_Strips; ++s)
        for (const char* r : k_StripRoles)
            add(QStringLiteral("%1%2").arg(QLatin1String(r)).arg(s), tr("Strip %1").arg(s));
    return list;
}

void ControlSurfaceManager::saveMap()
{
    QJsonObject o;
    for (auto it = m_map.constBegin(); it != m_map.constEnd(); ++it) o.insert(it.key(), it.value());
    writeSetting(QStringLiteral("map"), QJsonDocument(o).toJson(QJsonDocument::Compact));
    emit mapChanged();
}

void ControlSurfaceManager::learn(const QString& role)
{
    m_learning = role;
    m_learnStart = m_raw;
    emit learningChanged();
}

void ControlSurfaceManager::cancelLearn()
{
    if (m_learning.isEmpty()) return;
    m_learning.clear();
    emit learningChanged();
}

void ControlSurfaceManager::resetMap()
{
    m_map = defaultMap();
    resetTakeover();
    saveMap();
}

bool ControlSurfaceManager::exportMap(const QUrl& file) const
{
    if (!file.isLocalFile()) return false;
    QJsonObject map;
    for (auto it = m_map.constBegin(); it != m_map.constEnd(); ++it)
        map.insert(it.key(), it.value());
    QJsonObject cal;
    for (auto it = m_calibration.constBegin(); it != m_calibration.constEnd(); ++it)
        cal.insert(QString::number(it.key()), QJsonObject { { QStringLiteral("min"), it->min },
                                                            { QStringLiteral("max"), it->max } });
    const QJsonObject root { { QStringLiteral("format"), QStringLiteral("luma-surface-map") },
                             { QStringLiteral("version"), 1 },
                             { QStringLiteral("map"), map },
                             { QStringLiteral("calibration"), cal },
                             { QStringLiteral("deadzone"), m_deadzone } };
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::WriteOnly)) return false;
    return f.write(QJsonDocument(root).toJson()) > 0;
}

bool ControlSurfaceManager::importMap(const QUrl& file)
{
    if (!file.isLocalFile()) return false;
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("luma-surface-map"))
        return false;
    const QJsonObject map = root.value(QStringLiteral("map")).toObject();
    if (map.isEmpty()) return false;
    m_map.clear();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it)
        m_map.insert(it.key(), it.value().toString());
    m_calibration.clear();
    const QJsonObject cal = root.value(QStringLiteral("calibration")).toObject();
    for (auto it = cal.constBegin(); it != cal.constEnd(); ++it) {
        const QJsonObject o = it.value().toObject();
        m_calibration.insert(it.key().toInt(), { o.value(QStringLiteral("min")).toInt(0),
                                                 o.value(QStringLiteral("max")).toInt(4095) });
    }
    if (root.contains(QStringLiteral("deadzone")))
        setDeadzone(root.value(QStringLiteral("deadzone")).toInt(m_deadzone));
    resetTakeover();
    saveMap();
    saveCalibration();
    return true;
}

// --- Calibración ---

void ControlSurfaceManager::saveCalibration()
{
    QJsonObject o;
    for (auto it = m_calibration.constBegin(); it != m_calibration.constEnd(); ++it)
        o.insert(QString::number(it.key()), QJsonObject { { QStringLiteral("min"), it->min },
                                                          { QStringLiteral("max"), it->max } });
    writeSetting(QStringLiteral("calibration"), QJsonDocument(o).toJson(QJsonDocument::Compact));
    emit calibrationChanged();
}

void ControlSurfaceManager::startCalibration()
{
    m_calibrationStep = 1;
    m_calibrationLow.clear();
    emit calibrationChanged();
}

void ControlSurfaceManager::nextCalibrationStep()
{
    if (m_calibrationStep == 1) {
        m_calibrationLow = m_raw;
        m_calibrationStep = 2;
    } else if (m_calibrationStep == 2) {
        // Solo los controles que han recorrido de verdad su camino; si el
        // máximo queda por debajo del mínimo, el control va al revés.
        for (auto it = m_calibrationLow.constBegin(); it != m_calibrationLow.constEnd(); ++it) {
            const int high = m_raw.value(it.key(), it.value());
            if (std::abs(high - it.value()) < k_CalibrationMinSpan) continue;
            m_calibration.insert(it.key(), { it.value(), high });
        }
        m_calibrationStep = 0;
        m_calibrationLow.clear();
        resetTakeover();
        saveCalibration();
        return;
    }
    emit calibrationChanged();
}

void ControlSurfaceManager::cancelCalibration()
{
    m_calibrationStep = 0;
    m_calibrationLow.clear();
    emit calibrationChanged();
}

void ControlSurfaceManager::resetCalibration()
{
    m_calibration.clear();
    resetTakeover();
    saveCalibration();
}

double ControlSurfaceManager::normalize(int id, int raw) const
{
    const Calibration c = m_calibration.value(id, Calibration {});
    if (c.max == c.min) return 0.0;
    double n = static_cast<double>(raw - c.min) / static_cast<double>(c.max - c.min);
    n = std::clamp(n, 0.0, 1.0);
    // Extremos firmes: el ruido del ADC no deja un fader en −80 dB en vez de −∞.
    if (n < 0.005) n = 0.0;
    if (n > 0.995) n = 1.0;
    return n;
}

// --- Entradas ---

void ControlSurfaceManager::setLastInput(const QString& text)
{
    if (m_lastInput == text) return;
    m_lastInput = text;
    emit lastInputChanged();
}

void ControlSurfaceManager::onAnalog(int id, int raw)
{
    m_raw.insert(id, raw);
    if (m_calibrationStep > 0) return; // calibrando: solo se miran las lecturas

    if (!m_learning.isEmpty()) {
        if (isAnalogRole(m_learning)) {
            if (!m_learnStart.contains(id)) m_learnStart.insert(id, raw);
            if (std::abs(raw - m_learnStart.value(id)) >= k_LearnAnalogDelta) {
                const QString key = QStringLiteral("A%1").arg(id);
                for (auto it = m_map.begin(); it != m_map.end();)
                    it = it.value() == m_learning || it.key() == key ? m_map.erase(it)
                                                                     : std::next(it);
                m_map.insert(key, m_learning);
                setLastInput(tr("%1 → %2").arg(key, roleLabel(m_learning)));
                m_learning.clear();
                emit learningChanged();
                resetTakeover();
                saveMap();
            }
        }
        return;
    }

    // Zona muerta: el ruido del ADC no mueve nada; los extremos sí llegan.
    const int last = m_accepted.value(id, -100000);
    if (std::abs(raw - last) < m_deadzone && raw != 0 && raw != surface::k_AnalogMax) return;
    m_accepted.insert(id, raw);

    const QString role = m_map.value(QStringLiteral("A%1").arg(id));
    setLastInput(role.isEmpty()
                     ? QStringLiteral("A%1 = %2").arg(id).arg(raw)
                     : QStringLiteral("A%1 = %2 · %3").arg(id).arg(raw).arg(roleLabel(role)));
    if (role.isEmpty()) return;
    applyContinuous(role, normalize(id, raw));
}

double ControlSurfaceManager::currentValue(const QString& role) const
{
    if (role == QLatin1String("master"))
        return m_engine && m_engine->masterBus()
                   ? dsp::fader::positionForGain(m_engine->masterBus()->channelMasterVolume())
                   : 0.0;
    int strip = 0;
    const bool fader = !strippedRole(role, "fader", &strip).isEmpty();
    if (!fader && strippedRole(role, "pan", &strip).isEmpty()) return -1.0;
    const int ch = channelForStrip(strip);
    const AudioChannel* channel = ch >= 0 && m_engine ? m_engine->channelAt(ch) : nullptr;
    if (!channel) return -1.0;
    return fader ? dsp::fader::positionForGain(channel->volume())
                 : (static_cast<double>(channel->pan()) + 1.0) / 2.0;
}

void ControlSurfaceManager::applyContinuous(const QString& role, double input)
{
    const double current = currentValue(role);
    if (current < 0.0) return; // tira sin canal

    // Recogida: no actúa hasta alcanzar el valor actual; si el valor cambió
    // desde otro sitio (interfaz, cue, preset), hay que recogerlo de nuevo.
    Takeover& t = m_takeover[role];
    // Primera lectura (al saludar, la mesa manda todas sus posiciones): solo
    // se anota; un control nunca actúa sin que alguien lo mueva.
    if (t.lastInput < 0.0) {
        t.lastInput = input;
        emit surfaceStateChanged();
        return;
    }
    const bool wasEngaged = t.engaged;
    if (t.engaged && std::abs(current - t.lastApplied) > k_PickupWindow) t.engaged = false;
    if (!t.engaged) {
        // Recoge si llega al valor, si ya estaba en él al empezar a moverse o
        // si lo cruza entre dos lecturas.
        const bool near = std::abs(input - current) <= k_PickupWindow ||
                          std::abs(t.lastInput - current) <= k_PickupWindow;
        const bool crossed = (t.lastInput - current) * (input - current) <= 0.0;
        t.engaged = near || crossed;
    }
    t.lastInput = input;
    if (t.engaged != wasEngaged || !t.engaged) emit surfaceStateChanged();
    if (!t.engaged) return;

    bool ok = false;
    if (role == QLatin1String("master")) {
        ok = m_cmd->setMasterVolume(dsp::fader::gainForPosition(input));
    } else {
        int strip = 0;
        const int ch = !strippedRole(role, "fader", &strip).isEmpty() ? channelForStrip(strip) : -1;
        if (ch >= 0) {
            ok = m_cmd->setVolume(ch, dsp::fader::gainForPosition(input));
        } else if (!strippedRole(role, "pan", &strip).isEmpty()) {
            double pan = input * 2.0 - 1.0;
            if (std::abs(pan) < k_PanDetent) pan = 0.0;
            // Dentro del retén central no se repite la orden (no ensucia el proyecto).
            if (std::abs(pan - (current * 2.0 - 1.0)) < 1e-4) {
                t.lastApplied = current;
                return;
            }
            ok = m_cmd->setPan(channelForStrip(strip), pan);
        }
    }
    t.lastApplied = ok ? currentValue(role) : current;
}

void ControlSurfaceManager::onButton(int id, bool pressed)
{
    const QString key = QStringLiteral("B%1").arg(id);
    if (!m_learning.isEmpty()) {
        if (pressed && !isAnalogRole(m_learning)) {
            for (auto it = m_map.begin(); it != m_map.end();)
                it = it.value() == m_learning || it.key() == key ? m_map.erase(it) : std::next(it);
            m_map.insert(key, m_learning);
            setLastInput(tr("%1 → %2").arg(key, roleLabel(m_learning)));
            m_learning.clear();
            emit learningChanged();
            saveMap();
        }
        return;
    }
    const QString role = m_map.value(key);
    setLastInput(role.isEmpty()
                     ? QStringLiteral("%1 %2").arg(key, pressed ? tr("pressed") : tr("released"))
                     : QStringLiteral("%1 · %2 %3")
                           .arg(key, roleLabel(role), pressed ? tr("pressed") : tr("released")));
    if (role.isEmpty()) return;
    if (pressed)
        pressRole(role);
    else
        releaseRole(role);
}

void ControlSurfaceManager::pressRole(const QString& role)
{
    int strip = 0;
    if (!strippedRole(role, "mute", &strip).isEmpty()) {
        if (const int ch = channelForStrip(strip); ch >= 0) m_cmd->toggleMute(ch);
        return;
    }
    if (!strippedRole(role, "solo", &strip).isEmpty()) {
        if (const int ch = channelForStrip(strip); ch >= 0) m_cmd->toggleSolo(ch);
        return;
    }
    if (!strippedRole(role, "pfl", &strip).isEmpty()) {
        if (const int ch = channelForStrip(strip); ch >= 0) m_cmd->togglePfl(ch);
        return;
    }
    if (!strippedRole(role, "play", &strip).isEmpty()) {
        if (const int ch = channelForStrip(strip); ch >= 0) m_cmd->togglePlay(ch);
        return;
    }
    if (!strippedRole(role, "stop", &strip).isEmpty()) {
        if (const int ch = channelForStrip(strip); ch >= 0) m_cmd->stop(ch);
        return;
    }
    if (role == QLatin1String("go") || role == QLatin1String("goPedal")) {
        m_cmd->go();
    } else if (role == QLatin1String("back")) {
        m_cmd->back();
    } else if (role == QLatin1String("panic")) {
        m_cmd->panic();
    } else if (role == QLatin1String("setPrev")) {
        showSet(m_set - 1);
    } else if (role == QLatin1String("setNext")) {
        showSet(m_set + 1);
    } else if (role == QLatin1String("presetPrev") || role == QLatin1String("presetNext") ||
               role == QLatin1String("function")) {
        // Pulsación larga: cambio de preset, o salir del modo función.
        const bool function = role == QLatin1String("function");
        m_hold = {};
        m_hold.role = role;
        m_hold.ms = function ? m_exitHoldMs : m_presetHoldMs;
        m_hold.since.start();
        if (function && !m_cmd->showMode()) return; // corta: se activa al soltar
        if (m_hold.ms <= 0) {
            fireHold();
        } else {
            m_holdTimer->start(m_hold.ms);
            emit surfaceStateChanged();
        }
    }
}

void ControlSurfaceManager::releaseRole(const QString& role)
{
    if (m_hold.role != role) return;
    const bool function = role == QLatin1String("function");
    // FUNCIÓN: la pulsación corta activa el modo función.
    if (function && !m_hold.fired && !m_cmd->showMode()) m_cmd->setShowMode(true);
    m_holdTimer->stop();
    m_hold = {};
    emit surfaceStateChanged();
}

void ControlSurfaceManager::fireHold()
{
    if (m_hold.role.isEmpty() || m_hold.fired) return;
    m_hold.fired = true;
    if (m_hold.role == QLatin1String("function")) {
        m_cmd->setShowMode(false);
    } else if (m_presets) {
        const int step = m_hold.role == QLatin1String("presetNext") ? 1 : -1;
        const int target = std::clamp(m_presets->activePreset() + step, 0, m_presets->count() - 1);
        if (target != m_presets->activePreset()) m_cmd->selectPreset(target);
    }
    emit surfaceStateChanged();
}

QString ControlSurfaceManager::holdText() const
{
    if (m_hold.role.isEmpty() || m_hold.fired) return {};
    if (m_hold.role == QLatin1String("function"))
        return m_cmd->showMode() ? tr("Hold FUNCTION to leave show mode") : QString();
    if (!m_presets) return {};
    const int step = m_hold.role == QLatin1String("presetNext") ? 1 : -1;
    const int target = m_presets->activePreset() + step;
    if (target < 0 || target >= m_presets->count()) return tr("No more presets");
    return tr("Hold: P%1 %2").arg(target + 1).arg(m_presets->presetName(target));
}

bool ControlSurfaceManager::testing() const { return m_feedback->testing(); }

void ControlSurfaceManager::testDisplays()
{
    if (m_status == Connected) m_feedback->startTest();
}

// --- Set y recogida ---

int ControlSurfaceManager::setCount() const
{
    const int channels = m_engine ? m_engine->channelCount() : 0;
    return std::max(1, (channels + m_strips - 1) / std::max(1, m_strips));
}

void ControlSurfaceManager::showSet(int set)
{
    set = std::clamp(set, 0, setCount() - 1);
    if (set == m_set) return;
    m_set = set;
    resetTakeover();
    emit setChanged();
}

int ControlSurfaceManager::channelForStrip(int strip) const
{
    if (!m_engine || strip < 1 || strip > m_strips) return -1;
    const QVariantList order = m_engine->channelOrder();
    const int index = m_set * m_strips + strip - 1;
    if (index < 0 || index >= order.size() || index >= m_engine->channelCount()) return -1;
    return order.at(index).toInt();
}

void ControlSurfaceManager::resetTakeover()
{
    m_takeover.clear();
    // Las posiciones físicas se conocen (la mesa las manda al saludar): se
    // conservan para indicar hacia dónde mover cada control.
    for (auto it = m_accepted.constBegin(); it != m_accepted.constEnd(); ++it) {
        const QString role = m_map.value(QStringLiteral("A%1").arg(it.key()));
        if (!role.isEmpty()) m_takeover[role].lastInput = normalize(it.key(), it.value());
    }
    emit surfaceStateChanged();
}

int ControlSurfaceManager::direction(const QString& role) const
{
    const auto it = m_takeover.constFind(role);
    if (it == m_takeover.constEnd() || it->lastInput < 0.0) return 0;
    const double current = currentValue(role);
    if (current < 0.0) return 0;
    if (it->engaged && std::abs(current - it->lastApplied) <= k_PickupWindow) return 0;
    if (std::abs(it->lastInput - current) <= k_PickupWindow) return 0;
    return it->lastInput < current ? 1 : -1;
}

int ControlSurfaceManager::faderDirection(int strip) const
{
    return direction(QStringLiteral("fader%1").arg(strip));
}

int ControlSurfaceManager::dialDirection(int strip) const
{
    return direction(QStringLiteral("pan%1").arg(strip));
}

int ControlSurfaceManager::masterDirection() const { return direction(QStringLiteral("master")); }
