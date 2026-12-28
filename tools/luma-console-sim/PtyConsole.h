// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Simulador de la mesa de control: hace de Raspberry Pi Pico. Abre un
// pseudoterminal y habla por él el protocolo 2 exactamente igual que el
// firmware, así Luma lo abre como un puerto serie más (y lo encuentra solo:
// la ruta queda en el archivo que también lee SerialSurface).

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QHash>
#include <QStringList>
#include <QVector>
#include <QtQmlIntegration>

class QSocketNotifier;
class QTimer;

class PtyConsole final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString portPath READ portPath CONSTANT FINAL)
    Q_PROPERTY(QString error READ error CONSTANT FINAL)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged FINAL)
    // Por tira: { name, color, state, flags, position, duration, db, pan,
    //             kFader, kDial, playing }  (position/duration en segundos)
    Q_PROPERTY(QVariantList strips READ strips NOTIFY stripsChanged FINAL)
    Q_PROPERTY(QStringList lines READ lines NOTIFY generalChanged FINAL)
    Q_PROPERTY(int set READ set NOTIFY generalChanged FINAL)
    Q_PROPERTY(QString preset READ preset NOTIFY generalChanged FINAL)
    Q_PROPERTY(int masterDb READ masterDb NOTIFY generalChanged FINAL)
    Q_PROPERTY(bool showMode READ showMode NOTIFY generalChanged FINAL)
    Q_PROPERTY(int brightness READ brightness NOTIFY generalChanged FINAL)
    Q_PROPERTY(QStringList log READ log NOTIFY logChanged FINAL)
    Q_PROPERTY(bool usbConnected READ usbConnected WRITE setUsbConnected NOTIFY usbChanged FINAL)

public:
    static constexpr int k_Strips = 8;

    explicit PtyConsole(QObject* parent = nullptr);
    ~PtyConsole() override;

    [[nodiscard]] QString portPath() const { return m_path; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] bool connected() const { return m_connected; }
    [[nodiscard]] QVariantList strips() const;
    [[nodiscard]] QStringList lines() const { return m_lines; }
    [[nodiscard]] int set() const { return m_set; }
    [[nodiscard]] QString preset() const { return m_preset; }
    [[nodiscard]] int masterDb() const { return m_masterDb; }
    [[nodiscard]] bool showMode() const { return m_showMode; }
    [[nodiscard]] int brightness() const { return m_brightness; }
    [[nodiscard]] QStringList log() const { return m_log; }
    [[nodiscard]] bool usbConnected() const { return m_usb; }
    void setUsbConnected(bool connected);

    // Controles físicos (ids del mapa por defecto: ver ControlSurfaceManager).
    Q_INVOKABLE void analog(int id, int value);
    Q_INVOKABLE void button(int id, bool pressed);
    // Posición actual de una tira, interpolada mientras suena (segundos).
    Q_INVOKABLE double position(int strip) const;

signals:
    void connectedChanged();
    void stripsChanged();
    void generalChanged();
    void logChanged();
    void usbChanged();

private:
    struct Strip
    {
        QString name;
        QString color { QStringLiteral("#000000") };
        int state { 0 };
        QString flags;
        double position { 0.0 };
        double duration { 0.0 };
        qint64 positionAt { 0 }; // ms del reloj al recibir T
        int db { -960 };
        int pan { 0 };
        int kFader { 0 };
        int kDial { 0 };
    };

    void readPty();
    void handleLine(const QByteArray& line);
    void write(const QByteArray& data);
    void tick();
    void addLog(const QString& text);
    void setConnected(bool connected);

    int m_master { -1 };
    int m_slaveKeep { -1 }; // mantiene el pty vivo aunque Luma lo cierre
    QString m_path;
    QString m_error;
    QSocketNotifier* m_notifier { nullptr };
    QTimer* m_timer { nullptr };
    QByteArray m_buffer;
    QElapsedTimer m_clock;
    qint64 m_lastRx { -100000 };
    qint64 m_lastHello { -100000 };
    qint64 m_lastBeat { 0 };
    bool m_connected { false };
    bool m_usb { true };

    QVector<Strip> m_strips;
    QStringList m_lines { QString(), QString(), QString() };
    int m_set { 1 };
    QString m_preset;
    int m_masterDb { 0 };
    bool m_showMode { false };
    int m_brightness { 10 };
    QHash<int, int> m_analog; // posición de cada potenciómetro
    QStringList m_log;
};
