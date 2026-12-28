// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "PtyConsole.h"

#include "control/SurfaceProtocol.h"

#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTime>
#include <QTimer>
#include <QVariantMap>

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

namespace {

// La misma ruta que SerialSurface::simulatorPortFile().
QString portFile()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return QDir(dir).filePath(QStringLiteral("luma-console-sim.port"));
}

constexpr int k_HelloEveryMs = 2000;
constexpr int k_BeatEveryMs = 1000;
constexpr int k_LumaTimeoutMs = 3000;

} // namespace

PtyConsole::PtyConsole(QObject* parent)
    : QObject(parent)
    , m_strips(k_Strips)
{
    m_clock.start();
    // Posiciones iniciales: faders abajo, diales al centro, master a 0 dB aprox.
    for (int s = 0; s < k_Strips; ++s) {
        m_analog.insert(surface::physicalId(1, s), 0);
        m_analog.insert(surface::physicalId(2, s), surface::k_AnalogMax / 2);
    }
    m_analog.insert(surface::physicalId(1, 8), 3200);

    m_master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (m_master < 0 || grantpt(m_master) != 0 || unlockpt(m_master) != 0) {
        m_error = tr("Could not create the virtual serial port: %1")
                      .arg(QString::fromLocal8Bit(strerror(errno)));
        return;
    }
    m_path = QString::fromLocal8Bit(ptsname(m_master));
    termios tio {};
    if (tcgetattr(m_master, &tio) == 0) {
        cfmakeraw(&tio);
        tcsetattr(m_master, TCSANOW, &tio);
    }
    m_slaveKeep = ::open(ptsname(m_master), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (m_slaveKeep >= 0 && tcgetattr(m_slaveKeep, &tio) == 0) {
        cfmakeraw(&tio);
        tcsetattr(m_slaveKeep, TCSANOW, &tio);
    }

    QFile f(portFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(m_path.toUtf8() + '\n');

    m_notifier = new QSocketNotifier(m_master, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &PtyConsole::readPty);

    m_timer = new QTimer(this);
    m_timer->setInterval(100);
    connect(m_timer, &QTimer::timeout, this, &PtyConsole::tick);
    m_timer->start();
    addLog(tr("Virtual port: %1").arg(m_path));
}

PtyConsole::~PtyConsole()
{
    QFile f(portFile());
    if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).trimmed() == m_path) {
        f.close();
        f.remove();
    }
    if (m_slaveKeep >= 0) ::close(m_slaveKeep);
    if (m_master >= 0) ::close(m_master);
}

void PtyConsole::addLog(const QString& text)
{
    m_log.prepend(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz ")) + text);
    while (m_log.size() > 60) m_log.removeLast();
    emit logChanged();
}

void PtyConsole::setConnected(bool connected)
{
    if (m_connected == connected) return;
    m_connected = connected;
    addLog(connected ? tr("Luma connected") : tr("Luma disconnected"));
    emit connectedChanged();
}

void PtyConsole::setUsbConnected(bool connected)
{
    if (m_usb == connected) return;
    m_usb = connected;
    // Sin USB la Pico no recibe ni envía nada; al volver saluda de nuevo.
    if (!connected) setConnected(false);
    m_lastHello = -100000;
    addLog(connected ? tr("USB plugged in") : tr("USB unplugged"));
    emit usbChanged();
}

void PtyConsole::write(const QByteArray& data)
{
    if (m_master < 0 || !m_usb) return;
    if (::write(m_master, data.constData(), static_cast<size_t>(data.size())) < 0 &&
        errno != EAGAIN)
        addLog(tr("Write error: %1").arg(QString::fromLocal8Bit(strerror(errno))));
}

void PtyConsole::analog(int id, int value)
{
    value = std::clamp(value, 0, surface::k_AnalogMax);
    if (m_analog.value(id, -1) == value) return;
    m_analog.insert(id, value);
    if (m_connected) write(surface::analog(id, value));
}

void PtyConsole::button(int id, bool pressed)
{
    if (m_connected) write(surface::button(id, pressed));
}

void PtyConsole::readPty()
{
    char buf[1024];
    for (;;) {
        const ssize_t n = ::read(m_master, buf, sizeof buf);
        if (n <= 0) break;
        if (!m_usb) continue; // desenchufado: se pierde
        m_buffer.append(buf, n);
    }
    qsizetype nl = 0;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        handleLine(line);
    }
    if (m_buffer.size() > 4096) m_buffer.clear();
}

void PtyConsole::handleLine(const QByteArray& line)
{
    const surface::Outgoing m = surface::parseOutgoing(line);
    if (m.type == surface::Outgoing::Invalid) {
        if (!line.trimmed().isEmpty())
            addLog(tr("Ignored: %1").arg(QString::fromUtf8(line.left(60))));
        return;
    }
    m_lastRx = m_clock.elapsed();
    if (m.type == surface::Outgoing::Welcome) {
        setConnected(true);
        // Como la Pico: al ser aceptada manda la posición de todos los controles.
        QByteArray all;
        for (auto it = m_analog.constBegin(); it != m_analog.constEnd(); ++it)
            all += surface::analog(it.key(), it.value());
        write(all);
        return;
    }
    if (!m_connected) return;

    const int s = m.strip - 1;
    const bool stripOk = s >= 0 && s < k_Strips;
    switch (m.type) {
    case surface::Outgoing::Name:
        if (stripOk) m_strips[s].name = m.text;
        break;
    case surface::Outgoing::Color:
        if (stripOk) m_strips[s].color = m.color.name();
        break;
    case surface::Outgoing::State:
        if (stripOk) {
            // El tiempo sigue desde donde iba al cambiar de estado.
            m_strips[s].position = position(m.strip);
            m_strips[s].positionAt = m_clock.elapsed();
            m_strips[s].state = m.state;
            m_strips[s].flags = m.flags;
        }
        break;
    case surface::Outgoing::Time:
        if (stripOk) {
            m_strips[s].position = m.a / 10.0;
            m_strips[s].duration = m.b / 10.0;
            m_strips[s].positionAt = m_clock.elapsed();
        }
        break;
    case surface::Outgoing::Level:
        if (stripOk) {
            m_strips[s].db = m.a;
            m_strips[s].pan = m.b;
        }
        break;
    case surface::Outgoing::Pickup:
        if (stripOk) {
            m_strips[s].kFader = m.a;
            m_strips[s].kDial = m.b;
        }
        break;
    case surface::Outgoing::Line:
        m_lines[m.strip - 1] = m.text;
        emit generalChanged();
        return;
    case surface::Outgoing::Status:
        m_set = m.set;
        m_preset = m.preset;
        m_masterDb = m.masterDb;
        m_showMode = m.showMode;
        emit generalChanged();
        return;
    case surface::Outgoing::Brightness:
        m_brightness = m.a;
        emit generalChanged();
        return;
    default: return;
    }
    emit stripsChanged();
}

double PtyConsole::position(int strip) const
{
    const int s = strip - 1;
    if (s < 0 || s >= k_Strips) return 0.0;
    const Strip& st = m_strips.at(s);
    double pos = st.position;
    if (st.state == surface::StripPlaying) pos += (m_clock.elapsed() - st.positionAt) / 1000.0;
    return st.duration > 0.0 ? std::min(pos, st.duration) : pos;
}

void PtyConsole::tick()
{
    if (!m_usb) return;
    const qint64 now = m_clock.elapsed();
    if (!m_connected && now - m_lastHello >= k_HelloEveryMs) {
        m_lastHello = now;
        write(surface::hello(surface::k_ProtocolVersion, k_Strips));
    }
    if (m_connected) {
        if (now - m_lastBeat >= k_BeatEveryMs) {
            m_lastBeat = now;
            write(surface::heartbeat());
        }
        if (now - m_lastRx > k_LumaTimeoutMs) setConnected(false);
    }
}

QVariantList PtyConsole::strips() const
{
    QVariantList list;
    for (const Strip& s : m_strips)
        list.append(QVariantMap { { QStringLiteral("name"), s.name },
                                  { QStringLiteral("color"), s.color },
                                  { QStringLiteral("state"), s.state },
                                  { QStringLiteral("flags"), s.flags },
                                  { QStringLiteral("duration"), s.duration },
                                  { QStringLiteral("db"), s.db / 10.0 },
                                  { QStringLiteral("pan"), s.pan },
                                  { QStringLiteral("kFader"), s.kFader },
                                  { QStringLiteral("kDial"), s.kDial } });
    return list;
}
