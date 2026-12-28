// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "SerialSurface.h"

#include "SurfaceProtocol.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

Q_LOGGING_CATEGORY(lcSurface, "luma.surface")

namespace serialsurface {

namespace {
constexpr int k_RetryMs = 1500;
constexpr qsizetype k_MaxBuffer = 8 * surface::k_MaxLine;
} // namespace

// Vive en el hilo del puerto: todo lo que toca QSerialPort pasa aquí.
class Worker final : public QObject
{
    Q_OBJECT

public:
    Worker() = default;

    void setPort(const QString& port)
    {
        if (port == m_wanted) return;
        m_wanted = port;
        if (m_running) {
            closePort();
            tryOpen();
        }
    }

    void start()
    {
        if (!m_retry) {
            m_retry = new QTimer(this);
            m_retry->setInterval(k_RetryMs);
            connect(m_retry, &QTimer::timeout, this, &Worker::tryOpen);
        }
        m_running = true;
        m_retry->start();
        tryOpen();
    }

    void stop()
    {
        m_running = false;
        if (m_retry) m_retry->stop();
        closePort();
    }

    void write(const QByteArray& data)
    {
        if (!m_port || !m_port->isOpen()) return;
        if (m_port->write(data) != data.size()) {
            qCWarning(lcSurface) << "write failed on" << m_port->portName()
                                 << m_port->errorString();
            closePort();
        }
    }

signals:
    void lineReceived(const QByteArray& line);
    void openChanged(bool open, const QString& port);
    void errorOccurred(const QString& message);

private:
    QString resolvePort() const
    {
        if (!m_wanted.isEmpty()) return m_wanted;
        for (const QSerialPortInfo& info : QSerialPortInfo::availablePorts())
            if (info.hasVendorIdentifier() &&
                info.vendorIdentifier() == SerialSurface::k_PicoVendorId)
                return info.systemLocation();
        return SerialSurface::simulatorPort();
    }

    void tryOpen()
    {
        if (!m_running || (m_port && m_port->isOpen())) return;
        const QString path = resolvePort();
        if (path.isEmpty()) return;

        if (!m_port) {
            m_port = new QSerialPort(this);
            connect(m_port, &QSerialPort::readyRead, this, &Worker::readLines);
            connect(m_port, &QSerialPort::errorOccurred, this,
                    [this](QSerialPort::SerialPortError e) {
                        if (e == QSerialPort::ResourceError || e == QSerialPort::PermissionError) {
                            if (m_port->isOpen()) {
                                qCWarning(lcSurface) << "port lost:" << m_port->errorString();
                                closePort();
                            }
                        }
                    });
        }
        m_port->setPortName(path);
        m_port->setBaudRate(115200);
        if (!m_port->open(QIODevice::ReadWrite)) {
            const QString err = m_port->error() == QSerialPort::PermissionError
                                    ? tr("No permission to open %1: add your user to the "
                                         "dialout (Debian, Ubuntu, Fedora) or uucp (Arch) group "
                                         "and log in again.")
                                          .arg(path)
                                    : tr("Could not open %1: %2").arg(path, m_port->errorString());
            if (err != m_lastError) {
                m_lastError = err;
                qCWarning(lcSurface) << err;
                emit errorOccurred(err);
            }
            return;
        }
        // La Pico (stdio USB) solo considera conectado el puerto con DTR.
        m_port->setDataTerminalReady(true);
        m_port->clear();
        m_buffer.clear();
        m_lastError.clear();
        qCInfo(lcSurface) << "surface port open:" << path;
        emit openChanged(true, path);
    }

    void closePort()
    {
        if (!m_port || !m_port->isOpen()) return;
        const QString path = m_port->portName();
        m_port->close();
        m_buffer.clear();
        emit openChanged(false, path);
    }

    void readLines()
    {
        m_buffer += m_port->readAll();
        qsizetype nl = 0;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            if (line.size() <= surface::k_MaxLine) emit lineReceived(line);
        }
        // Basura sin saltos de línea: se descarta para no crecer sin límite.
        if (m_buffer.size() > k_MaxBuffer) m_buffer.clear();
    }

    QSerialPort* m_port { nullptr };
    QTimer* m_retry { nullptr };
    QString m_wanted;
    QString m_lastError;
    QByteArray m_buffer;
    bool m_running { false };
};

} // namespace serialsurface

using serialsurface::Worker;

SerialSurface::SerialSurface(QObject* parent)
    : SurfaceTransport(parent)
{
    m_thread = new QThread(this);
    m_thread->setObjectName(QStringLiteral("LumaSurface"));
    m_worker = new Worker();
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &Worker::lineReceived, this, &SurfaceTransport::lineReceived);
    connect(m_worker, &Worker::errorOccurred, this, &SurfaceTransport::errorOccurred);
    connect(m_worker, &Worker::openChanged, this, &SerialSurface::onOpenChanged);
    m_thread->start();
}

SerialSurface::~SerialSurface()
{
    QMetaObject::invokeMethod(m_worker, &Worker::stop, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
}

void SerialSurface::setPort(const QString& port)
{
    QMetaObject::invokeMethod(m_worker, [w = m_worker, port]() { w->setPort(port); });
}

void SerialSurface::start() { QMetaObject::invokeMethod(m_worker, &Worker::start); }

void SerialSurface::stop() { QMetaObject::invokeMethod(m_worker, &Worker::stop); }

void SerialSurface::send(const QByteArray& data)
{
    QMetaObject::invokeMethod(m_worker, [w = m_worker, data]() { w->write(data); });
}

bool SerialSurface::isOpen() const
{
    QMutexLocker lock(&m_mutex);
    return m_open;
}

QString SerialSurface::openPort() const
{
    QMutexLocker lock(&m_mutex);
    return m_openPort;
}

void SerialSurface::onOpenChanged(bool open, const QString& port)
{
    {
        QMutexLocker lock(&m_mutex);
        m_open = open;
        m_openPort = open ? port : QString();
    }
    emit openChanged(open, port);
}

QString SerialSurface::simulatorPortFile()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return QDir(dir).filePath(QStringLiteral("luma-console-sim.port"));
}

QString SerialSurface::simulatorPort()
{
    QFile f(simulatorPortFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString path = QString::fromUtf8(f.readAll()).trimmed();
    return QFileInfo::exists(path) ? path : QString();
}

QVariantList SerialSurface::availablePorts() const
{
    QVariantList list;
    for (const QSerialPortInfo& info : QSerialPortInfo::availablePorts()) {
        const bool pico = info.hasVendorIdentifier() && info.vendorIdentifier() == k_PicoVendorId;
        QString label = info.portName();
        if (!info.description().isEmpty()) label += QStringLiteral(" · ") + info.description();
        list.append(QVariantMap { { QStringLiteral("name"), info.systemLocation() },
                                  { QStringLiteral("label"), label },
                                  { QStringLiteral("pico"), pico },
                                  { QStringLiteral("simulator"), false } });
    }
    const QString sim = simulatorPort();
    if (!sim.isEmpty())
        list.append(QVariantMap { { QStringLiteral("name"), sim },
                                  { QStringLiteral("label"), tr("Simulator (%1)").arg(sim) },
                                  { QStringLiteral("pico"), false },
                                  { QStringLiteral("simulator"), true } });
    return list;
}

#include "SerialSurface.moc"
