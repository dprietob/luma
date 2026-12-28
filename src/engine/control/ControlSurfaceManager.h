// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Mesa de control física (fase 9).
//
// Recibe del transporte (SerialSurface o el simulador) las líneas del
// protocolo 2 y las convierte en llamadas a ControlCommands, igual que el
// teclado, OSC y MIDI: no toca el motor directamente. Lleva:
//
// - El set visible: las 8 tiras controlan los canales 1–8, 9–16… en el orden
//   en que se ven en Luma.
// - La recogida de faders y diales (no son motorizados): tras cambiar de set
//   o de preset, al conectar o si el valor cambia desde otro sitio, un control
//   no actúa hasta pasar por el valor actual.
// - Las pulsaciones largas (cambiar de preset y salir del modo función), con
//   tiempos configurables.
// - El mapa de id físicos a funciones, editable con modo «aprender», y la
//   calibración de extremos de faders y diales.
//
// Si la mesa se desconecta, el audio sigue tal cual: solo se olvidan las
// posiciones para que al volver nada salte. La configuración se guarda en las
// preferencias de la aplicación, no en el proyecto.

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class AudioEngine;
class ControlCommands;
class CueList;
class PresetManager;
class QSettings;
class QTimer;
class SurfaceFeedback;
class SurfaceTransport;

class ControlSurfaceManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY settingsChanged FINAL)
    // Vacío: automático (la Pico por su VID/PID, o el simulador).
    Q_PROPERTY(QString port READ port WRITE setPort NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QVariantList ports READ ports NOTIFY portsChanged FINAL)
    Q_PROPERTY(int status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString openPort READ openPort NOTIFY statusChanged FINAL)
    Q_PROPERTY(int stripCount READ stripCount NOTIFY statusChanged FINAL)
    Q_PROPERTY(int presetHoldMs READ presetHoldMs WRITE setPresetHoldMs NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int exitHoldMs READ exitHoldMs WRITE setExitHoldMs NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY settingsChanged FINAL)
    // Zona muerta de faders y diales, en pasos del ADC (0–4095).
    Q_PROPERTY(int deadzone READ deadzone WRITE setDeadzone NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int currentSet READ currentSet NOTIFY setChanged FINAL)
    Q_PROPERTY(int setCount READ setCount NOTIFY setChanged FINAL)
    // Controles: [{ role, label, group, physical, analog }]
    Q_PROPERTY(QVariantList controls READ controls NOTIFY mapChanged FINAL)
    Q_PROPERTY(QString learning READ learning NOTIFY learningChanged FINAL)
    // 0 sin calibrar en curso, 1 esperando el mínimo, 2 esperando el máximo.
    Q_PROPERTY(int calibrationStep READ calibrationStep NOTIFY calibrationChanged FINAL)
    Q_PROPERTY(bool calibrated READ calibrated NOTIFY calibrationChanged FINAL)
    // Último control recibido («B32 → mute1 pulsado»), para comprobar el montaje.
    Q_PROPERTY(QString lastInput READ lastInput NOTIFY lastInputChanged FINAL)

public:
    enum Status : int {
        Disabled = 0,
        Searching,    // buscando el puerto
        Opened,       // puerto abierto, esperando el HELLO
        Connected,    // saludo hecho
        NoResponse,   // sin latido en k_TimeoutMs
        Incompatible, // versión de protocolo distinta
    };
    Q_ENUM(Status)

    static constexpr int k_DefaultPresetHoldMs = 1000;
    static constexpr int k_DefaultExitHoldMs = 2000;
    static constexpr int k_DefaultBrightness = 10;
    static constexpr int k_DefaultDeadzone = 12;
    static constexpr int k_TimeoutMs = 3000;
    static constexpr double k_PickupWindow = 0.02;

    // settings == nullptr: no se lee ni se guarda nada (pruebas).
    ControlSurfaceManager(SurfaceTransport* transport, ControlCommands* commands,
                          AudioEngine* engine, PresetManager* presets, CueList* cues,
                          QSettings* settings = nullptr, QObject* parent = nullptr);
    ~ControlSurfaceManager() override;

    // Empieza a buscar la mesa si está activada.
    void start();

    [[nodiscard]] bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    [[nodiscard]] QString port() const { return m_port; }
    void setPort(const QString& port);
    [[nodiscard]] QVariantList ports() const { return m_ports; }
    [[nodiscard]] int status() const { return m_status; }
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QString openPort() const { return m_openPort; }
    [[nodiscard]] int stripCount() const { return m_strips; }
    [[nodiscard]] int presetHoldMs() const { return m_presetHoldMs; }
    void setPresetHoldMs(int ms);
    [[nodiscard]] int exitHoldMs() const { return m_exitHoldMs; }
    void setExitHoldMs(int ms);
    [[nodiscard]] int brightness() const { return m_brightness; }
    void setBrightness(int level);
    [[nodiscard]] int deadzone() const { return m_deadzone; }
    void setDeadzone(int steps);

    [[nodiscard]] int currentSet() const { return m_set; }
    [[nodiscard]] int setCount() const;
    [[nodiscard]] QVariantList controls() const;
    [[nodiscard]] QString learning() const { return m_learning; }
    [[nodiscard]] int calibrationStep() const { return m_calibrationStep; }
    [[nodiscard]] bool calibrated() const { return !m_calibration.isEmpty(); }
    [[nodiscard]] QString lastInput() const { return m_lastInput; }

    Q_INVOKABLE void refreshPorts();
    Q_INVOKABLE void learn(const QString& role);
    Q_INVOKABLE void cancelLearn();
    Q_INVOKABLE void resetMap();
    Q_INVOKABLE bool exportMap(const QUrl& file) const;
    Q_INVOKABLE bool importMap(const QUrl& file);
    Q_INVOKABLE void startCalibration();
    Q_INVOKABLE void nextCalibrationStep();
    Q_INVOKABLE void cancelCalibration();
    Q_INVOKABLE void resetCalibration();
    // Durante unos segundos, todas las pantallas y LEDs muestran una prueba.
    Q_INVOKABLE void testDisplays();
    Q_INVOKABLE void showSet(int set);

    // --- Para el publicador de estado y las pruebas ---
    // Canal (id del motor) de una tira 1–8 en el set visible; −1 si no hay.
    [[nodiscard]] int channelForStrip(int strip) const;
    // Recogida pendiente de una tira: 1 subir, −1 bajar, 0 recogido.
    [[nodiscard]] int faderDirection(int strip) const;
    [[nodiscard]] int dialDirection(int strip) const;
    [[nodiscard]] int masterDirection() const;
    // Aviso de una pulsación larga en curso (vacío si no hay).
    [[nodiscard]] QString holdText() const;
    [[nodiscard]] bool testing() const;
    // Mapa por defecto de la mesa de 8 canales: «A0» → «fader1»…
    [[nodiscard]] static QHash<QString, QString> defaultMap();
    [[nodiscard]] QHash<QString, QString> map() const { return m_map; }
    // Entrada directa (la usa el transporte; públicas para las pruebas).
    void handleLine(const QByteArray& line);
    void handleOpen(bool open, const QString& port);

signals:
    void settingsChanged();
    void portsChanged();
    void statusChanged();
    void setChanged();
    void mapChanged();
    void learningChanged();
    void calibrationChanged();
    void lastInputChanged();
    // El set, una recogida o una pulsación larga han cambiado (publicador).
    void surfaceStateChanged();

private:
    struct Takeover
    {
        bool engaged { false };
        double lastInput { -1.0 };   // última posición física (0–1); −1 sin datos
        double lastApplied { -1.0 }; // último valor que aplicó la mesa
    };
    struct Calibration
    {
        int min { 0 };
        int max { 4095 };
    };
    struct Hold
    {
        QString role;
        QElapsedTimer since;
        int ms { 0 };
        bool fired { false };
    };

    void setStatus(int status);
    void onAnalog(int id, int raw);
    void onButton(int id, bool pressed);
    void applyContinuous(const QString& role, double input);
    void pressRole(const QString& role);
    void releaseRole(const QString& role);
    void fireHold();
    void resetTakeover();
    double currentValue(const QString& role) const;
    int direction(const QString& role) const;
    void checkAlive();
    void setLastInput(const QString& text);
    void writeSetting(const QString& key, const QVariant& value);
    void saveMap();
    void saveCalibration();
    void loadSettings();
    [[nodiscard]] double normalize(int id, int raw) const;
    [[nodiscard]] QString roleLabel(const QString& role) const;

    SurfaceTransport* m_transport;
    ControlCommands* m_cmd;
    AudioEngine* m_engine;
    PresetManager* m_presets;
    CueList* m_cues;
    QSettings* m_settings;
    SurfaceFeedback* m_feedback { nullptr };

    bool m_enabled { false };
    QString m_port;
    QVariantList m_ports;
    int m_status { Disabled };
    QString m_openPort;
    int m_strips { 8 };
    int m_presetHoldMs { k_DefaultPresetHoldMs };
    int m_exitHoldMs { k_DefaultExitHoldMs };
    int m_brightness { k_DefaultBrightness };
    int m_deadzone { k_DefaultDeadzone };

    int m_set { 0 };
    QHash<QString, QString> m_map;         // «A3» → «fader4»
    QHash<int, Calibration> m_calibration; // por id analógico
    QHash<int, int> m_raw;                 // última lectura de cada id analógico
    QHash<int, int> m_accepted;            // última lectura aceptada (zona muerta)
    QHash<QString, Takeover> m_takeover;   // por función continua
    Hold m_hold;
    QTimer* m_holdTimer { nullptr };
    QTimer* m_aliveTimer { nullptr };
    QElapsedTimer m_lastData;

    QString m_learning;
    QHash<int, int> m_learnStart; // id analógico → lectura al empezar a aprender
    int m_calibrationStep { 0 };
    QHash<int, int> m_calibrationLow;
    QString m_lastInput;
};
