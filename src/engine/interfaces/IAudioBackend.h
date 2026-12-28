// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <QStringList>

struct AudioDeviceInfo
{
    int index { -1 };
    QString name;
    int channels { 2 }; // canales de salida (pares estéreo = channels / 2)
    QString hostApi;    // "ALSA", "JACK Audio Connection Kit"…
};

// Destino de un bus de salida (0 MAIN, 1 AUX, 2… salidas extra): un par de
// canales del dispositivo principal (route 0) o del segundo (route 1).
// route −1: apagado (lo que se mande a ese bus suena por MAIN).
struct OutputRoute
{
    int route { -1 };
    int pair { 0 }; // 0: canales 1-2, 1: canales 3-4…
    bool operator==(const OutputRoute& o) const { return route == o.route && pair == o.pair; }
};

// Estado de la salida principal para la barra superior.
struct AudioStreamStatus
{
    bool running { false };
    QString deviceName;
    double sampleRate { 0.0 };
    double latencyMs { 0.0 };
    quint64 glitches { 0 }; // bloques tardíos + underflows desde que arrancó
};

class IAudioBackend : public QObject
{
    Q_OBJECT

public:
    static constexpr int k_InvalidVoice = -1;

    explicit IAudioBackend(QObject* parent = nullptr)
        : QObject(parent)
    {}
    ~IAudioBackend() override = default;

    [[nodiscard]] virtual bool initialize() = 0;

    virtual void shutdown() = 0;

    // Carga síncrona: decodifica en el hilo que llama. Solo para tests y
    // herramientas; la aplicación usa loadSourceAsync().
    [[nodiscard]] virtual int loadSource(const QString& filePath) = 0;

    // Carga en segundo plano: devuelve el id de la voz enseguida y emite
    // voiceReady() o voiceFailed() al terminar. Las órdenes que reciba la voz
    // mientras tanto (volumen, play, salto…) se aplican en cuanto esté lista.
    [[nodiscard]] virtual int loadSourceAsync(const QString& filePath) = 0;

    // Decodifica el archivo en segundo plano para tenerlo en caché; emite
    // preloadFinished() al terminar.
    virtual void preloadDecode(const QString& filePath) = 0;

    virtual void releaseSource(int voiceId) = 0;

    // Funde la voz a silencio en `seconds` y la libera al terminar. La voz
    // deja de pertenecer a quien la pidió: no se emiten más avisos con su id
    // que deban atenderse (cambio de preset con fundido).
    virtual void fadeOutAndRelease(int voiceId, double seconds) = 0;

    virtual void playVoice(int voiceId, bool restart) = 0;
    virtual void stopVoice(int voiceId) = 0;
    virtual void pauseVoice(int voiceId) = 0;

    virtual void setVoiceVolume(int voiceId, float volume) = 0;

    // Fundido de volumen ejecutado por el motor, muestra a muestra, con una de
    // las curvas de fade::Mode. Al terminar emite voiceRampFinished. Un
    // setVoiceVolume() posterior o cancelVoiceRamp() lo interrumpen.
    virtual void rampVoiceVolume(int voiceId, float target, double seconds, int curve) = 0;
    // Detiene el fundido en el volumen que tenga en ese momento.
    virtual void cancelVoiceRamp(int voiceId) = 0;
    virtual void setVoicePan(int voiceId, float pan) = 0;
    virtual void setVoiceLooping(int voiceId, bool looping) = 0;

    virtual void setVoiceAux(int voiceId, bool aux) = 0;
    // Bus de salida de la voz (0 MAIN, 1 AUX, 2… salidas extra). Un bus sin
    // destino suena por MAIN.
    virtual void setVoiceOutput(int voiceId, int output) { setVoiceAux(voiceId, output == 1); }

    // Silencio efectivo de la voz (mute del canal o solo de otro canal). Se
    // aplica en el motor con una rampa corta, sin tocar el volumen del fader.
    virtual void setVoiceMute(int voiceId, bool muted) = 0;
    // Escucha previa (PFL): copia la señal antes del fader a la salida AUX.
    virtual void setVoicePfl(int voiceId, bool pfl) = 0;
    // Ganancia de ajuste fija (normalización de sonoridad), lineal.
    virtual void setVoiceTrim(int voiceId, float gain) = 0;

    // Arranque planificado en el motor para los flows: la voz empieza en la
    // muestra exacta en que `watchVoiceId` cumple la condición. Con
    // ArmAfterStart, cuando lleva `seconds` sonando desde su último arranque;
    // con ArmBeforeEnd, cuando le quedan `seconds` para el final (sin bucle).
    // Al arrancar emite voiceArmedStartFired.
    enum ArmMode : int { ArmAfterStart = 0, ArmBeforeEnd = 1 };
    virtual void armVoiceStart(int voiceId, int watchVoiceId, int mode, double seconds) = 0;
    virtual void cancelVoiceArm(int voiceId) = 0;

    // Sonoridad integrada (LUFS) medida al decodificar; NaN si no se conoce.
    [[nodiscard]] virtual double voiceLoudness(int voiceId) const = 0;

    virtual void setVoiceReverb(int voiceId, bool enabled, float roomSize, float damping,
                                float mix) = 0;
    virtual void setVoicePitch(int voiceId, bool enabled, float semitones) = 0;
    virtual void setVoiceSpeed(int voiceId, bool enabled, float tempo) = 0;
    virtual void setVoiceEq(int voiceId, bool enabled, const QList<float>& gainsDb) = 0;
    // Orden de la cadena de efectos (permutación de fx::Stage).
    virtual void setVoiceFxOrder(int voiceId, const QList<int>& order) = 0;

    virtual void setVoiceRegion(int voiceId, double startFrac, double endFrac) = 0;
    virtual void setVoicePlayhead(int voiceId, double seconds) = 0;
    [[nodiscard]] virtual double voiceDurationSeconds(int voiceId) const = 0;
    [[nodiscard]] virtual QList<float> voiceWaveform(int voiceId, int buckets) const = 0;

    virtual void refreshDevices() = 0;
    [[nodiscard]] virtual QList<AudioDeviceInfo> outputDevices() const = 0;
    virtual void setOutputDevices(int mainIndex, int auxIndex) = 0;
    // Destino de cada bus (índice = bus). Los que falten quedan apagados,
    // salvo MAIN (siempre 1-2 del principal si no se dice otra cosa).
    virtual void setOutputRouting(const QList<OutputRoute>& routes) { Q_UNUSED(routes) }
    // Sistema de audio: vacío = automático; si no, el nombre de la API de
    // PortAudio ("JACK Audio Connection Kit", "ALSA"…).
    virtual void setHostApi(const QString& hostApi) { Q_UNUSED(hostApi) }
    [[nodiscard]] virtual QStringList hostApis() const { return {}; }
    // Frames por bloque (0: el de por defecto). Con JACK manda el servidor.
    virtual void setBufferFrames(int frames) { Q_UNUSED(frames) }

    virtual void setChannelMasterVolume(float volume) = 0;

    enum PanLaw : int {
        PanConstantPower = 0, // potencia constante, 0 dB en el centro (Luma 2.0)
        PanBalance = 1,       // balance lineal de Luma 1.0
    };
    virtual void setPanLaw(int law) { Q_UNUSED(law) }

    virtual void panic() = 0;

    [[nodiscard]] virtual AudioStreamStatus streamStatus() const { return {}; }

signals:
    void vuLevelReady(int voiceId, float left, float right);

    void channelBusVuReady(float left, float right);
    // Pico de cada bus de salida activo desde el último aviso.
    void outputBusVuReady(int bus, float left, float right);

    void voicePositionReady(int voiceId, float position);

    void voiceFinished(int voiceId);

    // Carga asíncrona.
    void voiceReady(int voiceId);
    void voiceFailed(int voiceId, const QString& error);
    void voiceLoadProgress(int voiceId, float progress);
    void preloadFinished(const QString& filePath, bool ok);

    // Volumen real de una voz mientras el motor la funde (unas 30 veces por
    // segundo), para que la interfaz muestre el fader moviéndose.
    void voiceVolumeReady(int voiceId, float volume);
    void voiceRampFinished(int voiceId);

    // Una voz armada con armVoiceStart() ha empezado a sonar.
    void voiceArmedStartFired(int voiceId);

    // Sonoridad a corto plazo del master (LUFS, −70 = silencio).
    void masterLoudnessReady(float shortTermLufs);

    // Reducción de ganancia del limitador del master en dB (0 o negativa).
    void limiterReductionReady(float reductionDb);

    void errorOccurred(const QString& message);
};
