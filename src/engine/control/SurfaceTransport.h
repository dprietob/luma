// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Transporte de la mesa de control: entrega líneas completas del protocolo y
// envía las de Luma. La implementación real es SerialSurface (QSerialPort en
// un hilo propio); las pruebas usan un transporte simulado.

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantList>

class SurfaceTransport : public QObject
{
    Q_OBJECT

public:
    explicit SurfaceTransport(QObject* parent = nullptr)
        : QObject(parent)
    {}
    ~SurfaceTransport() override = default;

    // Puerto que se usará: vacío = automático (la Pico por su VID/PID o, si no
    // hay ninguna, el simulador).
    virtual void setPort(const QString& port) = 0;
    // Empieza a buscar y a reconectar solo; stop() cierra y deja de buscar.
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void send(const QByteArray& data) = 0;

    [[nodiscard]] virtual bool isOpen() const = 0;
    [[nodiscard]] virtual QString openPort() const = 0;
    // Puertos disponibles: [{ name, label, pico, simulator }].
    [[nodiscard]] virtual QVariantList availablePorts() const { return {}; }

signals:
    void lineReceived(const QByteArray& line);
    // El puerto se abrió (true) o se cerró / se perdió (false).
    void openChanged(bool open, const QString& port);
    void errorOccurred(const QString& message);
};
