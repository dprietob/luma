// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include "interfaces/IAudioBackend.h"

#include "backend/AudioFileDecoder.h"
#include "backend/DecodeService.h"
#include "dsp/Limiter.h"
#include "dsp/Loudness.h"
#include "dsp/SmoothedValue.h"
#include "rt/SpscQueue.h"

#include <QHash>
#include <QList>
#include <QElapsedTimer>
#include <QMutex>

#include <portaudio.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

class QTimer;
class VoiceEffects;

// Backend de audio sobre PortAudio.
//
// Reglas de hilos (fase 1 del plan 2.0):
// - El hilo de control (interfaz) es el único que crea, modifica y destruye
//   voces. Las protege m_voiceMutex, que el hilo de audio NUNCA toma.
// - El hilo de audio lee una lista de voces publicada con un puntero atómico
//   (RCU). Cuando el control la sustituye, la antigua y las voces retiradas se
//   destruyen más tarde en el hilo de control (reclaim), cuando ninguna ruta
//   de audio puede estar usándolas. El callback no reserva ni libera memoria.
// - Las órdenes con orden (play, pausa, stop, salto, volumen, fundidos) viajan
//   por una cola SPSC por voz; los parámetros continuos (panorama, bucle,
//   región, salida) son atómicos.
class PortAudioBackend final : public IAudioBackend
{
    Q_OBJECT

public:
    // Métricas del hilo de audio, acumuladas desde el arranque. Las escribe el
    // callback con atómicos relajados y se leen desde el hilo principal.
    struct RenderStats
    {
        quint64 blocks { 0 };      // bloques renderizados
        quint64 lateBlocks { 0 };  // bloques que superaron su presupuesto de tiempo
        quint64 underflows { 0 };  // underflows de salida notificados por PortAudio
        double maxBlockMs { 0.0 }; // peor tiempo de render de un bloque
        double budgetMs { 0.0 };   // presupuesto del último bloque (frames / sample rate)
    };

    explicit PortAudioBackend(QObject* parent = nullptr);
    ~PortAudioBackend() override;

    [[nodiscard]] bool initialize() override;
    void shutdown() override;

    [[nodiscard]] int loadSource(const QString& filePath) override;
    [[nodiscard]] int loadSourceAsync(const QString& filePath) override;
    void preloadDecode(const QString& filePath) override;
    void releaseSource(int voiceId) override;
    void fadeOutAndRelease(int voiceId, double seconds) override;

    void playVoice(int voiceId, bool restart) override;
    void stopVoice(int voiceId) override;
    void pauseVoice(int voiceId) override;

    void setVoiceVolume(int voiceId, float volume) override;
    void rampVoiceVolume(int voiceId, float target, double seconds, int curve) override;
    void cancelVoiceRamp(int voiceId) override;
    void setVoicePan(int voiceId, float pan) override;
    void setVoiceLooping(int voiceId, bool looping) override;
    void setVoiceAux(int voiceId, bool aux) override;
    void setVoiceMute(int voiceId, bool muted) override;
    void setVoicePfl(int voiceId, bool pfl) override;
    void setVoiceTrim(int voiceId, float gain) override;
    void armVoiceStart(int voiceId, int watchVoiceId, int mode, double seconds) override;
    void cancelVoiceArm(int voiceId) override;
    [[nodiscard]] double voiceLoudness(int voiceId) const override;

    void setVoiceReverb(int voiceId, bool enabled, float roomSize, float damping,
                        float mix) override;
    void setVoiceDelay(int voiceId, bool enabled, float timeMs, float feedback, float mix) override;
    void setVoiceDistortion(int voiceId, bool enabled, float drive, float mix) override;
    void setVoicePitch(int voiceId, bool enabled, float semitones) override;
    void setVoiceSpeed(int voiceId, bool enabled, float tempo) override;
    void setVoiceEq(int voiceId, bool enabled, const QList<float>& gainsDb) override;
    void setVoiceFxOrder(int voiceId, const QList<int>& order) override;

    void setVoiceRegion(int voiceId, double startFrac, double endFrac) override;
    void setVoicePlayhead(int voiceId, double seconds) override;
    [[nodiscard]] double voiceDurationSeconds(int voiceId) const override;
    [[nodiscard]] QList<float> voiceWaveform(int voiceId, int buckets) const override;

    void refreshDevices() override;
    [[nodiscard]] QList<AudioDeviceInfo> outputDevices() const override;
    void setOutputDevices(int mainIndex, int auxIndex) override;

    void setChannelMasterVolume(float volume) override;
    void setPanLaw(int law) override;

    void panic() override;
    [[nodiscard]] AudioStreamStatus streamStatus() const override;

    void setDecodeCacheBytes(qint64 bytes);
    [[nodiscard]] DecodeService* decodeService() const;

    // Renderiza `frameCount` frames de la ruta indicada. La llama el callback
    // de PortAudio; los tests y el banco de pruebas la llaman directamente.
    void renderRoute(float* output, unsigned long frameCount, bool auxRoute);

    [[nodiscard]] RenderStats renderStats() const;

    // Destruye la memoria retirada que ya no puede estar usando el hilo de
    // audio. Se llama sola en cada tick del VU; pública para los tests.
    void reclaim();
    [[nodiscard]] int pendingReclaims() const;

    // Volumen real de una voz (el del motor, incluido un fundido en curso).
    [[nodiscard]] float voiceCurrentVolume(int voiceId) const;
    // Sonoridad a corto plazo de la salida principal (para tests y diagnóstico).
    [[nodiscard]] float masterShortTermLufs() const;

private slots:
    void onVuTimerTick();

private:
    struct VoiceCommand
    {
        enum Type : std::uint8_t {
            Play,
            Pause,
            Stop,
            Seek,
            SetVolume,
            Ramp,
            CancelRamp,
            ArmStart,
            CancelArm
        };
        Type type { Play };
        bool restart { false };
        int curve { 0 };       // curva del fundido o modo del arranque armado
        int watchVoice { -1 }; // voz observada por ArmStart
        float value { 0.0f };  // volumen o destino del fundido
        double amount { 0.0 }; // segundos del salto o del fundido
    };

    struct Voice
    {
        int id { k_InvalidVoice };
        QString filePath;
        std::shared_ptr<const DecodedAudio> audio;
        std::unique_ptr<VoiceEffects> fx;

        // --- Control → audio ---
        rt::SpscQueue<VoiceCommand, 256> commands;
        std::atomic<float> pan { 0.0f };
        std::atomic<bool> looping { false };
        std::atomic<bool> aux { false };
        std::atomic<bool> muted { false };
        std::atomic<bool> pfl { false };
        std::atomic<float> trim { 1.0f };
        std::atomic<float> tempo { 1.0f };
        // Para los arranques armados de otras voces (se leen desde la otra ruta).
        std::atomic<bool> playingNow { false };
        std::atomic<double> playedSeconds { 0.0 };     // desde el último arranque
        std::atomic<double> remainingSeconds { -1.0 }; // −1: en bucle o desconocido
        std::atomic<bool> armedStartFired { false };
        std::atomic<double> regionStart { 0.0 };
        std::atomic<double> regionEnd { 1.0 };

        // --- Audio → control ---
        std::atomic<double> positionFrames { 0.0 };
        std::atomic<float> peakLeft { 0.0f };
        std::atomic<float> peakRight { 0.0f };
        std::atomic<bool> finished { false };
        std::atomic<float> currentVolume { 1.0f };
        std::atomic<bool> rampActive { false };
        std::atomic<bool> rampFinished { false };
        std::atomic<bool> volumeDirty { false };

        // Exclusión entre las dos rutas de audio (principal y AUX).
        std::atomic<bool> rendering { false };

        // --- Estado propio del hilo de audio (solo con `rendering` tomado) ---
        bool playing { false };
        double readPos { 0.0 };
        bool stActive { false };
        std::uint32_t seenPanic { 0 };
        float volumeTarget { 1.0f };
        float volume { 1.0f };
        dsp::SmoothedValue gainLeft { 0.0f };
        dsp::SmoothedValue gainRight { 0.0f };
        bool gainsPrimed { false };
        bool rampRunning { false };
        float rampFrom { 0.0f };
        float rampTo { 0.0f };
        double rampSeconds { 0.0 };
        double rampTotalFrames { 0.0 };
        double rampDoneFrames { 0.0 };
        int rampCurve { 0 };

        // --- Solo hilo de control ---
        bool queueFullWarned { false };
        dsp::SmoothedValue postGain { 1.0f }; // mute × trim
        bool armed { false };
        int armWatchId { -1 };
        int armMode { 0 };
        double armSeconds { 0.0 };
        unsigned long startDelay { 0 }; // muestras de silencio al empezar el bloque
        bool releaseAfterRamp { false };
    };

    struct VoiceList
    {
        std::vector<Voice*> voices;
    };

    // Sincronización RCU de cada ruta de audio con el hilo de control.
    struct RouteSync
    {
        std::atomic<bool> inRender { false };
        std::atomic<std::uint64_t> epoch { 0 };
    };

    struct Retired
    {
        VoiceList* list { nullptr };
        std::vector<std::shared_ptr<Voice>> voices;
        bool busy[2] { false, false };
        std::uint64_t epoch[2] { 0, 0 };
    };

    // Estado de cada ruta que solo toca su propio hilo de audio.
    struct RouteState
    {
        dsp::SmoothedValue master { 0.85f };
        dsp::Limiter limiter;
        std::vector<float> scratch;
        std::vector<float> feed;
        std::atomic<float> reductionDb { 0.0f };
        std::vector<float> pflBus;
        dsp::ShortTermLoudness loudness;
        std::atomic<float> shortTermLufs { -70.0f };
    };

    struct StreamContext
    {
        PortAudioBackend* backend { nullptr };
        bool aux { false };
    };

    static int paCallback(const void* input, void* output, unsigned long frameCount,
                          const PaStreamCallbackTimeInfo* timeInfo,
                          PaStreamCallbackFlags statusFlags, void* userData);

    void renderBlock(const VoiceList& list, float* output, unsigned long frameCount, bool auxRoute);
    void applyCommands(Voice& voice);
    void renderVoice(Voice& voice, float* output, unsigned long frames, double outRate,
                     float* scratch, float* feed, float* pflBus);
    void resolveArmedStarts(const VoiceList& list, unsigned long frameCount, double outRate,
                            bool auxRoute);
    void computePanGains(float volume, float pan, float& left, float& right) const;

    [[nodiscard]] std::shared_ptr<Voice> voiceFor(int voiceId) const;
    [[nodiscard]] std::shared_ptr<Voice> createVoice(const QString& filePath);
    void onVoiceDecoded(int voiceId, const DecodeService::Audio& audio, const QString& error);
    void releaseExpiredOrphans(const QList<int>& rampDone);
    void sendCommand(Voice& voice, const VoiceCommand& command);
    void publishVoiceList(std::shared_ptr<Voice> removed = nullptr);
    [[nodiscard]] int nextVoiceId();

    void recordBlock(std::int64_t elapsedNs, unsigned long frameCount, double sampleRate,
                     bool underflow);
    void checkStreamHealth();

    [[nodiscard]] PaDeviceIndex preferredDefaultDevice() const;
    [[nodiscard]] PaDeviceIndex resolveDevice(int requestedIndex) const;
    [[nodiscard]] bool openStreamOn(PaDeviceIndex dev, PaStream** stream, void* userData,
                                    double* outSampleRate);
    void closeStream(PaStream** stream);
    void reconfigureStreams();

    PaStream* m_streamMain { nullptr };
    PaStream* m_streamAux { nullptr };
    StreamContext m_mainCtx { this, false };
    StreamContext m_auxCtx { this, true };
    bool m_initialized { false };
    bool m_paReady { false };
    std::atomic<bool> m_auxStreamActive { false };
    int m_reqMainIndex { -1 };
    int m_reqAuxIndex { -1 };
    PaDeviceIndex m_mainDeviceIndex { paNoDevice };
    PaDeviceIndex m_auxDeviceIndex { paNoDevice };
    QTimer* m_vuTimer { nullptr };

    // --- Voces (control) y lista publicada (audio) ---
    mutable QMutex m_voiceMutex;
    QHash<int, std::shared_ptr<Voice>> m_voices;
    int m_nextVoiceId { 0 };
    std::atomic<VoiceList*> m_rtList { nullptr };
    RouteSync m_routeSync[2];
    std::vector<Retired> m_retired;

    // --- Decodificación en segundo plano y caché ---
    DecodeService* m_decoder { nullptr };

    // Voces huérfanas fundiéndose antes de liberarse (id → plazo máximo).
    QHash<int, qint64> m_orphanDeadlines;
    QElapsedTimer m_clock;

    // --- Parámetros globales ---
    std::atomic<float> m_channelMasterVolume { 0.85f };
    std::atomic<int> m_panLaw { PanConstantPower };
    std::atomic<std::uint32_t> m_panicSeq { 0 };

    std::atomic<float> m_channelBusPeakLeft { 0.0f };
    std::atomic<float> m_channelBusPeakRight { 0.0f };

    RouteState m_route[2];
    // PFL: la ruta principal deja aquí la escucha previa (estéreo intercalado)
    // y la ruta AUX la mezcla en su salida.
    rt::SpscQueue<float, 32768> m_pflRing;
    float m_lastReportedLufs { -70.0f };

    double m_outputSampleRate { static_cast<double>(k_SampleRate) };
    double m_outputLatencyMs { 0.0 };
    double m_auxSampleRate { static_cast<double>(k_SampleRate) };

    // --- Métricas ---
    std::atomic<quint64> m_statBlocks { 0 };
    std::atomic<quint64> m_statLateBlocks { 0 };
    std::atomic<quint64> m_statUnderflows { 0 };
    std::atomic<std::int64_t> m_statMaxBlockNs { 0 };
    std::atomic<std::int64_t> m_statBudgetNs { 0 };
    quint64 m_reportedLateBlocks { 0 };
    quint64 m_reportedUnderflows { 0 };
    int m_statsReportTicks { 0 };
    std::uint64_t m_healthEpoch[2] { 0, 0 };
    int m_healthStalledTicks[2] { 0, 0 };
    bool m_healthReported[2] { false, false };
    float m_lastReportedReduction { 0.0f };

    static constexpr int k_SampleRate = 48000;
    static constexpr int k_Channels = 2;
    static constexpr int k_FramesPerBuffer = 256;
    static constexpr int k_VuIntervalMs = 33;
    static constexpr int k_MaxBlockFrames = 8192;
    static constexpr int k_SmoothingFrames = 480;       // 10 ms a 48 kHz
    static constexpr int k_StatsReportEveryTicks = 150; // ~5 s
    static constexpr int k_StallTicks = 30;             // ~1 s sin callbacks
};
