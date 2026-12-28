// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Puerto serie de la mesa (Raspberry Pi Pico por USB, o el pseudoterminal del
// simulador). QSerialPort vive en un hilo propio: abrir, leer o un puerto que
// se cuelga nunca bloquean la interfaz ni el audio. Se reconecta solo.

#include "SurfaceTransport.h"

#include <QMutex>

class QThread;

namespace serialsurface {
class Worker;
}

class SerialSurface final : public SurfaceTransport
{
    Q_OBJECT

public:
    explicit SerialSurface(QObject* parent = nullptr);
    ~SerialSurface() override;

    void setPort(const QString& port) override;
    void start() override;
    void stop() override;
    void send(const QByteArray& data) override;

    [[nodiscard]] bool isOpen() const override;
    [[nodiscard]] QString openPort() const override;
    [[nodiscard]] QVariantList availablePorts() const override;

    // Vendor ID USB de la Raspberry Pi (Pico).
    static constexpr quint16 k_PicoVendorId = 0x2E8A;
    // Archivo donde el simulador deja la ruta de su pseudoterminal.
    [[nodiscard]] static QString simulatorPortFile();
    [[nodiscard]] static QString simulatorPort();

private:
    void onOpenChanged(bool open, const QString& port);

    QThread* m_thread { nullptr };
    serialsurface::Worker* m_worker { nullptr };
    mutable QMutex m_mutex;
    bool m_open { false };
    QString m_openPort;
};
