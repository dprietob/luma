// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include "interfaces/IAudioBackend.h"

#include <QHash>
#include <QStringList>
#include <QTimer>

#include <limits>

class MockAudioBackend final : public IAudioBackend
{
    Q_OBJECT

public:
    explicit MockAudioBackend(QObject* parent = nullptr)
        : IAudioBackend(parent)
    {}

    bool initialize() override { return true; }
    void shutdown() override {}

    int loadSource(const QString& filePath) override
    {
        const int id = m_nextVoiceId++;
        m_loaded.insert(id, filePath);
        return id;
    }
    // Carga asíncrona simulada: voiceReady (o voiceFailed si la ruta está en
    // failingPaths) llega tras asyncLoadDelayMs.
    int loadSourceAsync(const QString& filePath) override
    {
        const int id = m_nextVoiceId++;
        m_loaded.insert(id, filePath);
        ++asyncLoads;
        const bool fail = failingPaths.contains(filePath);
        QTimer::singleShot(asyncLoadDelayMs, this, [this, id, fail]() {
            if (!m_loaded.contains(id)) return;
            if (fail) {
                m_loaded.remove(id);
                emit voiceFailed(id, QStringLiteral("simulated decode failure"));
            } else {
                emit voiceReady(id);
            }
        });
        return id;
    }
    void preloadDecode(const QString& filePath) override
    {
        lastPreload = filePath;
        ++preloadCount;
        QTimer::singleShot(0, this, [this, filePath]() { emit preloadFinished(filePath, true); });
    }
    void releaseSource(int voiceId) override { m_loaded.remove(voiceId); }
    void fadeOutAndRelease(int voiceId, double seconds) override
    {
        lastFadeOutRelease = voiceId;
        lastFadeOutReleaseSeconds = seconds;
        m_loaded.remove(voiceId);
    }
    [[nodiscard]] bool isLoaded(int voiceId) const { return m_loaded.contains(voiceId); }

    void playVoice(int voiceId, bool restart) override
    {
        lastPlayed = voiceId;
        lastRestart = restart;
    }
    void stopVoice(int voiceId) override { lastStopped = voiceId; }
    void pauseVoice(int voiceId) override { lastPaused = voiceId; }

    void setVoiceVolume(int voiceId, float volume) override
    {
        lastVolume = volume;
        ++m_rampGen[voiceId]; // un volumen fijo interrumpe el fundido
    }

    // Simula el fundido del motor: al cabo de `seconds` publica el volumen
    // final y la señal de fin, salvo que se haya interrumpido antes.
    void rampVoiceVolume(int voiceId, float target, double seconds, int curve) override
    {
        lastRampVoice = voiceId;
        lastRampTarget = target;
        lastRampSeconds = seconds;
        lastRampCurve = curve;
        ++rampCount;
        const int gen = ++m_rampGen[voiceId];
        QTimer::singleShot(static_cast<int>(seconds * 1000.0 * rampTimeScale), this,
                           [this, voiceId, target, gen]() {
                               if (m_rampGen.value(voiceId) != gen) return;
                               emit voiceVolumeReady(voiceId, target);
                               emit voiceRampFinished(voiceId);
                           });
    }
    void cancelVoiceRamp(int voiceId) override
    {
        ++m_rampGen[voiceId];
        ++cancelRampCount;
    }
    void setVoicePan(int voiceId, float pan) override { Q_UNUSED(voiceId) lastPan = pan; }
    void setVoiceLooping(int, bool looping) override { lastLooping = looping; }
    void setVoiceAux(int, bool aux) override { lastAux = aux; }
    void setVoiceOutput(int voiceId, int output) override
    {
        lastAux = output == 1;
        voiceOutputs[voiceId] = output;
    }
    void setVoiceMute(int voiceId, bool muted) override { mutedVoices[voiceId] = muted; }
    void setVoicePfl(int voiceId, bool pfl) override { pflVoices[voiceId] = pfl; }
    void setVoiceTrim(int voiceId, float gain) override { trims[voiceId] = gain; }
    // Arranque armado: el test lo dispara con fireArmed().
    void armVoiceStart(int voiceId, int watchVoiceId, int mode, double seconds) override
    {
        armed[voiceId] = { watchVoiceId, mode, seconds };
    }
    void cancelVoiceArm(int voiceId) override { armed.remove(voiceId); }
    double voiceLoudness(int voiceId) const override
    {
        return loudness.value(voiceId, std::numeric_limits<double>::quiet_NaN());
    }
    void fireArmed(int voiceId)
    {
        if (armed.remove(voiceId) > 0) emit voiceArmedStartFired(voiceId);
    }

    void setVoiceReverb(int, bool, float, float, float) override {}
    void setVoicePitch(int, bool, float) override {}
    void setVoiceSpeed(int, bool, float) override {}
    void setVoiceEq(int, bool, const QList<float>&) override {}
    void setVoiceFxOrder(int voiceId, const QList<int>& order) override
    {
        fxOrders[voiceId] = order;
    }

    void setVoiceRegion(int, double start, double end) override
    {
        lastRegionStart = start;
        lastRegionEnd = end;
    }
    void setVoicePlayhead(int, double seconds) override { lastPlayhead = seconds; }
    double voiceDurationSeconds(int) const override { return 0.0; }
    QList<float> voiceWaveform(int, int) const override { return {}; }

    void refreshDevices() override {}
    QList<AudioDeviceInfo> outputDevices() const override { return devices; }
    void setOutputRouting(const QList<OutputRoute>& routes) override { lastRouting = routes; }
    void setHostApi(const QString& api) override { hostApi = api; }
    QStringList hostApis() const override
    {
        return { QStringLiteral("ALSA"), QStringLiteral("JACK Audio Connection Kit") };
    }
    void setBufferFrames(int frames) override { bufferFrames = frames; }
    QList<AudioDeviceInfo> devices;
    QList<OutputRoute> lastRouting;
    QHash<int, int> voiceOutputs;
    QString hostApi;
    int bufferFrames { 0 };
    void setOutputDevices(int mainIndex, int auxIndex) override
    {
        lastMainDevice = mainIndex;
        lastAuxDevice = auxIndex;
    }

    void setChannelMasterVolume(float volume) override { channelMasterVolume = volume; }

    void panic() override { panicCount++; }

    // --- Estado observable por los tests ---
    int lastPlayed { k_InvalidVoice };
    bool lastRestart { false };
    int lastStopped { k_InvalidVoice };
    int lastPaused { k_InvalidVoice };
    float lastVolume { -1.0f };
    float lastPan { 0.0f };
    bool lastLooping { false };
    bool lastAux { false };
    int lastMainDevice { -2 };
    int lastAuxDevice { -2 };
    float channelMasterVolume { -1.0f };
    int panicCount { 0 };
    double lastRegionStart { 0.0 };
    double lastRegionEnd { 1.0 };
    double lastPlayhead { -1.0 };
    QString lastPreload;
    int preloadCount { 0 };
    int asyncLoads { 0 };
    int asyncLoadDelayMs { 0 };
    QStringList failingPaths;
    struct Arm
    {
        int watch { -1 };
        int mode { 0 };
        double seconds { 0.0 };
    };
    QHash<int, bool> mutedVoices;
    QHash<int, bool> pflVoices;
    QHash<int, float> trims;
    QHash<int, Arm> armed;
    QHash<int, double> loudness;
    QHash<int, QList<int>> fxOrders;
    int lastFadeOutRelease { k_InvalidVoice };
    double lastFadeOutReleaseSeconds { -1.0 };
    int lastRampVoice { k_InvalidVoice };
    float lastRampTarget { -1.0f };
    double lastRampSeconds { -1.0 };
    int lastRampCurve { -1 };
    int rampCount { 0 };
    int cancelRampCount { 0 };
    // Escala del tiempo de los fundidos simulados (0 = inmediatos).
    double rampTimeScale { 1.0 };

private:
    int m_nextVoiceId { 0 };
    QHash<int, QString> m_loaded;
    QHash<int, int> m_rampGen;
};
