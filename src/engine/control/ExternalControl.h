// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Control externo (fase 5): OSC por UDP y MIDI por el secuenciador ALSA.
// Igual que el teclado y la futura mesa física, todo lo que llega se convierte
// en llamadas a ControlCommands; esta clase no toca el motor directamente.
//
// OSC usa un espacio de direcciones fijo (/luma/go, /luma/channel/3/play…;
// ver «External control» en el README) y puede enviar el estado a otro equipo.
// MIDI usa una lista de asignaciones editable con modo «aprender». La
// configuración se guarda en las preferencias de la aplicación, no en el
// proyecto.

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class AudioEngine;
class ControlCommands;
class CueList;
class MidiInput;
class PresetManager;
class QSettings;
class QTimer;
class QUdpSocket;

class ExternalControl final : public QObject
{
    Q_OBJECT

    // --- OSC ---
    Q_PROPERTY(bool oscEnabled READ oscEnabled WRITE setOscEnabled NOTIFY oscSettingsChanged FINAL)
    Q_PROPERTY(int oscPort READ oscPort WRITE setOscPort NOTIFY oscSettingsChanged FINAL)
    Q_PROPERTY(bool oscListening READ oscListening NOTIFY oscStatusChanged FINAL)
    Q_PROPERTY(QString oscError READ oscError NOTIFY oscStatusChanged FINAL)
    Q_PROPERTY(bool feedbackEnabled READ feedbackEnabled WRITE setFeedbackEnabled NOTIFY
                   oscSettingsChanged FINAL)
    // Vacío: se responde al último equipo que envió un mensaje.
    Q_PROPERTY(QString feedbackHost READ feedbackHost WRITE setFeedbackHost NOTIFY
                   oscSettingsChanged FINAL)
    Q_PROPERTY(int feedbackPort READ feedbackPort WRITE setFeedbackPort NOTIFY oscSettingsChanged
                   FINAL)

    // --- MIDI ---
    Q_PROPERTY(bool midiSupported READ midiSupported CONSTANT FINAL)
    Q_PROPERTY(bool midiEnabled READ midiEnabled WRITE setMidiEnabled NOTIFY midiSettingsChanged
                   FINAL)
    Q_PROPERTY(QString midiSource READ midiSource WRITE setMidiSource NOTIFY midiSettingsChanged
                   FINAL)
    Q_PROPERTY(QStringList midiSources READ midiSources NOTIFY midiStatusChanged FINAL)
    Q_PROPERTY(bool midiOpen READ midiOpen NOTIFY midiStatusChanged FINAL)
    Q_PROPERTY(int midiConnected READ midiConnected NOTIFY midiStatusChanged FINAL)
    Q_PROPERTY(QString midiError READ midiError NOTIFY midiStatusChanged FINAL)
    Q_PROPERTY(QVariantList midiBindings READ midiBindings NOTIFY midiBindingsChanged FINAL)
    // Asignación que espera un mensaje MIDI para aprenderlo (−1: ninguna).
    Q_PROPERTY(int learning READ learning NOTIFY learningChanged FINAL)

    // --- Comunes ---
    // Últimos mensajes recibidos, el más reciente primero:
    // {time, source: "OSC"|"MIDI", text, handled}.
    Q_PROPERTY(QVariantList monitor READ monitor NOTIFY monitorChanged FINAL)
    // Acciones asignables por MIDI: {id, label, target: none|channel|preset|cue, continuous}.
    Q_PROPERTY(QVariantList actions READ actions CONSTANT FINAL)

public:
    // settings == nullptr: no se lee ni se guarda nada (pruebas).
    ExternalControl(ControlCommands* commands, AudioEngine* engine, PresetManager* presets,
                    CueList* cues, QSettings* settings = nullptr, QObject* parent = nullptr);
    ~ExternalControl() override;

    // Abre el puerto OSC y la entrada MIDI según la configuración.
    void start();

    [[nodiscard]] bool oscEnabled() const;
    void setOscEnabled(bool enabled);
    [[nodiscard]] int oscPort() const;
    void setOscPort(int port);
    [[nodiscard]] bool oscListening() const;
    [[nodiscard]] QString oscError() const;
    [[nodiscard]] bool feedbackEnabled() const;
    void setFeedbackEnabled(bool enabled);
    [[nodiscard]] QString feedbackHost() const;
    void setFeedbackHost(const QString& host);
    [[nodiscard]] int feedbackPort() const;
    void setFeedbackPort(int port);

    [[nodiscard]] bool midiSupported() const;
    [[nodiscard]] bool midiEnabled() const;
    void setMidiEnabled(bool enabled);
    [[nodiscard]] QString midiSource() const;
    void setMidiSource(const QString& source);
    [[nodiscard]] QStringList midiSources() const;
    [[nodiscard]] bool midiOpen() const;
    [[nodiscard]] int midiConnected() const;
    [[nodiscard]] QString midiError() const;
    [[nodiscard]] QVariantList midiBindings() const;
    [[nodiscard]] int learning() const;

    [[nodiscard]] QVariantList monitor() const;
    [[nodiscard]] QVariantList actions() const;

    // Direcciones IPv4 de este equipo, para escribirlas en la mesa de luces.
    [[nodiscard]] Q_INVOKABLE QStringList localAddresses() const;
    // Texto de un mensaje MIDI de una asignación («Nota 60 · canal 1»).
    [[nodiscard]] Q_INVOKABLE QString describeTrigger(const QVariantMap& binding) const;

    // Asignaciones: {kind: note|cc|program, channel: 0 (cualquiera) o 1–16,
    // number: 0–127, action, target: canal/preset/cue desde 1 (0: el canal
    // seleccionado)}.
    Q_INVOKABLE int addMidiBinding(const QVariantMap& binding = {});
    Q_INVOKABLE bool setMidiBinding(int index, const QVariantMap& binding);
    Q_INVOKABLE bool removeMidiBinding(int index);
    Q_INVOKABLE void clearMidiBindings();
    Q_INVOKABLE bool learnMidi(int index);
    Q_INVOKABLE void cancelLearn();
    Q_INVOKABLE void refreshMidiSources();
    Q_INVOKABLE void clearMonitor();
    // Vuelve a enviar todo el estado (también /luma/refresh).
    Q_INVOKABLE void sendFullState();

    // Puntos de entrada (los usan el socket, el secuenciador y las pruebas).
    // Devuelven true si el mensaje se reconoció y la acción se aceptó.
    bool handleOsc(const QString& address, const QVariantList& args,
                   const QHostAddress& sender = {}, quint16 senderPort = 0);
    bool handleMidi(int kind, int channel, int number, int value);

    // Estado que se enviaría por OSC (dirección → argumentos); para pruebas.
    [[nodiscard]] QHash<QString, QVariantList> stateSnapshot() const;

signals:
    void oscSettingsChanged();
    void oscStatusChanged();
    void midiSettingsChanged();
    void midiStatusChanged();
    void midiBindingsChanged();
    void learningChanged();
    void monitorChanged();
    // Cada mensaje de estado enviado (pruebas).
    void feedbackSent(const QString& address, const QVariantList& args);

private:
    struct Binding
    {
        int kind { 0 };    // 0 nota, 1 cc, 2 program change
        int channel { 0 }; // 0 = cualquiera
        int number { 0 };
        QString action;
        int target { 1 };
    };
    struct Pickup
    {
        bool engaged { false };
        double lastInput { -1.0 };
        double lastApplied { -1.0 };
    };

    void openOsc();
    void readDatagrams();
    void openMidi();
    void onMidiReceived(int kind, int channel, int number, int value);
    void sendFeedback();
    void send(const QString& address, const QVariantList& args);
    void log(const QString& source, const QString& text, bool handled);
    void saveBindings();
    void loadSettings();
    void writeSetting(const QString& key, const QVariant& value);

    bool trigger(const QString& action, int target);
    bool continuous(const Binding& binding, int bindingIndex, int value);
    int resolveChannel(int target) const;
    static Binding bindingFromMap(const QVariantMap& map);
    static QVariantMap bindingToMap(const Binding& binding);
    [[nodiscard]] bool isContinuous(const QString& action) const;

    ControlCommands* m_cmd;
    AudioEngine* m_engine;
    PresetManager* m_presets;
    CueList* m_cues;
    QSettings* m_settings;

    QUdpSocket* m_socket { nullptr };
    QTimer* m_feedbackTimer { nullptr };
    QTimer* m_monitorTimer { nullptr };
    std::unique_ptr<MidiInput> m_midi;

    bool m_oscEnabled { false };
    int m_oscPort { 8000 };
    QString m_oscError;
    bool m_feedbackEnabled { false };
    QString m_feedbackHost;
    int m_feedbackPort { 9000 };
    QHostAddress m_lastSender;
    QHash<QString, QVariantList> m_sentState;

    bool m_midiEnabled { false };
    QString m_midiSource;
    QList<Binding> m_bindings;
    QHash<int, Pickup> m_pickup; // por índice de asignación
    QHash<int, int> m_lastCc;    // (canal << 8 | cc) → último valor
    int m_learning { -1 };

    QVariantList m_monitor;
    bool m_started { false };
};
