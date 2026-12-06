// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Tests del motor de tiempo real (fase 1 del plan 2.0): fundidos ejecutados
// por el motor, suavizado de parámetros, limitador, ley de panorama y la
// liberación diferida de voces con el hilo de audio en marcha.

#include "backend/PortAudioBackend.h"
#include "dsp/FadeCurves.h"

#include "TestAudio.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <sndfile.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

class TstEngineRt : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_const; // 10 s de señal constante 0,5 a 48 kHz

    static QString writeConst(const QString& path, int frames, float value)
    {
        SF_INFO info {};
        info.samplerate = 48000;
        info.channels = 1;
        info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
        SNDFILE* snd = sf_open(path.toLocal8Bit().constData(), SFM_WRITE, &info);
        Q_ASSERT(snd);
        std::vector<float> buf(static_cast<size_t>(frames), value);
        sf_writef_float(snd, buf.data(), frames);
        sf_close(snd);
        return path;
    }

    static void render(PortAudioBackend& backend, unsigned long frames,
                       std::vector<float>* out = nullptr)
    {
        std::vector<float> buf(frames * 2, 0.0f);
        backend.renderRoute(buf.data(), frames, false);
        if (out) *out = std::move(buf);
    }

    int loadPlaying(PortAudioBackend& backend, float volume)
    {
        const int id = backend.loadSource(m_const);
        Q_ASSERT(id >= 0);
        backend.setVoiceVolume(id, volume);
        backend.playVoice(id, true);
        return id;
    }

private slots:
    void initTestCase();
    void ramp_shouldFollowLinearCurve_sampleAccurately();
    void ramp_shouldFollowEaseCurve();
    void ramp_shouldEmitFinished_andPublishVolume();
    void ramp_shouldBeInterrupted_bySetVolume();
    void ramp_shouldCompleteImmediately_whenVoicePaused();
    void ramp_shouldFinishOnTime_whileMainThreadIsBlocked();
    void volumeChange_shouldBeSmoothed();
    void master_shouldBeSmoothed();
    void limiter_shouldKeepBusUnderThreshold();
    void panLaw_constantPower_shouldKeepCenterAndBoostSides();
    void panic_shouldStopAllVoices();
    void voices_shouldBeReclaimed_whileAudioThreadRuns();
    void largeBlocks_shouldBeRenderedCompletely();
};

void TstEngineRt::initTestCase()
{
    QVERIFY(m_dir.isValid());
    m_const = writeConst(m_dir.filePath(QStringLiteral("const.wav")), 48000 * 10, 0.5f);
}

void TstEngineRt::ramp_shouldFollowLinearCurve_sampleAccurately()
{
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 0.0f);
    render(backend, 480);

    // 0,1 s = 4.800 frames; bloques de 240 para caer justo en cada cuarto.
    backend.rampVoiceVolume(id, 1.0f, 0.1, fade::Linear);
    for (int quarter = 1; quarter <= 4; ++quarter) {
        for (int b = 0; b < 5; ++b) render(backend, 240);
        const float expected = 0.25f * static_cast<float>(quarter);
        QVERIFY2(qAbs(backend.voiceCurrentVolume(id) - expected) < 1e-3f,
                 qPrintable(QStringLiteral("q%1: %2 vs %3")
                                .arg(quarter)
                                .arg(backend.voiceCurrentVolume(id))
                                .arg(expected)));
    }
}

void TstEngineRt::ramp_shouldFollowEaseCurve()
{
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 0.0f);
    render(backend, 480);
    backend.rampVoiceVolume(id, 1.0f, 0.1, fade::EaseIn);
    for (int b = 0; b < 10; ++b) render(backend, 240); // t = 0,5
    QVERIFY(qAbs(backend.voiceCurrentVolume(id) -
                 static_cast<float>(fade::sample(fade::EaseIn, 0.5))) < 1e-3f);
    QVERIFY(qAbs(backend.voiceCurrentVolume(id) - 0.25f) < 1e-3f);
}

void TstEngineRt::ramp_shouldEmitFinished_andPublishVolume()
{
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 0.8f);
    render(backend, 480);
    backend.rampVoiceVolume(id, 0.2f, 0.05, fade::Linear);

    QSignalSpy finished(&backend, &IAudioBackend::voiceRampFinished);
    QSignalSpy volume(&backend, &IAudioBackend::voiceVolumeReady);
    render(backend, 1024);
    QVERIFY(QMetaObject::invokeMethod(&backend, "onVuTimerTick"));
    QCOMPARE(finished.count(), 0);
    QVERIFY(volume.count() >= 1); // fundido en curso: se publica el volumen

    render(backend, 2048);
    QVERIFY(QMetaObject::invokeMethod(&backend, "onVuTimerTick"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toInt(), id);
    QVERIFY(qAbs(volume.last().at(1).toFloat() - 0.2f) < 1e-4f);
}

void TstEngineRt::ramp_shouldBeInterrupted_bySetVolume()
{
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 0.0f);
    render(backend, 480);
    backend.rampVoiceVolume(id, 1.0f, 1.0, fade::Linear);
    render(backend, 4800);
    backend.setVoiceVolume(id, 0.3f);
    render(backend, 48000);

    QSignalSpy finished(&backend, &IAudioBackend::voiceRampFinished);
    QVERIFY(QMetaObject::invokeMethod(&backend, "onVuTimerTick"));
    QCOMPARE(finished.count(), 0);
    QVERIFY(qAbs(backend.voiceCurrentVolume(id) - 0.3f) < 1e-4f);
}

void TstEngineRt::ramp_shouldCompleteImmediately_whenVoicePaused()
{
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 1.0f);
    render(backend, 480);
    backend.pauseVoice(id);
    backend.rampVoiceVolume(id, 0.0f, 5.0, fade::Linear);
    render(backend, 256);
    QSignalSpy finished(&backend, &IAudioBackend::voiceRampFinished);
    QVERIFY(QMetaObject::invokeMethod(&backend, "onVuTimerTick"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(backend.voiceCurrentVolume(id), 0.0f);
}

void TstEngineRt::ramp_shouldFinishOnTime_whileMainThreadIsBlocked()
{
    // Criterio de la fase 1: el fundido lo termina el hilo de audio a su hora
    // aunque el hilo principal esté bloqueado. Un hilo hace de callback a
    // ritmo real (bloques de 256 frames cada 5,33 ms) mientras el principal
    // duerme sin atender eventos.
    PortAudioBackend backend;
    const int id = loadPlaying(backend, 0.0f);
    render(backend, 480);
    backend.rampVoiceVolume(id, 1.0f, 0.5, fade::Linear); // 24.000 frames

    std::atomic<long> finishedAtFrame { -1 };
    std::thread audio([&]() {
        constexpr unsigned long k_Block = 256;
        std::vector<float> buf(k_Block * 2);
        auto next = std::chrono::steady_clock::now();
        for (long frame = 0; frame < 48000; frame += k_Block) {
            backend.renderRoute(buf.data(), k_Block, false);
            if (finishedAtFrame.load() < 0 && backend.voiceCurrentVolume(id) >= 1.0f)
                finishedAtFrame.store(frame + static_cast<long>(k_Block));
            next += std::chrono::microseconds(5333);
            std::this_thread::sleep_until(next);
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(1200)); // hilo principal "congelado"
    audio.join();

    QVERIFY2(finishedAtFrame.load() >= 24000 && finishedAtFrame.load() <= 24000 + 256,
             qPrintable(QStringLiteral("finished at frame %1").arg(finishedAtFrame.load())));
}

void TstEngineRt::volumeChange_shouldBeSmoothed()
{
    PortAudioBackend backend;
    backend.setChannelMasterVolume(1.0f);
    const int id = loadPlaying(backend, 0.0f);
    render(backend, 2048);

    backend.setVoiceVolume(id, 1.0f);
    std::vector<float> out;
    render(backend, 2048, &out);
    float maxStep = 0.0f;
    for (size_t f = 1; f < out.size() / 2; ++f)
        maxStep = std::max(maxStep, std::fabs(out[f * 2] - out[(f - 1) * 2]));
    // 0,5 de señal repartidos en 480 muestras (10 ms): ~0,001 por muestra.
    QVERIFY2(maxStep < 0.002f, qPrintable(QStringLiteral("max step %1").arg(maxStep)));
    QVERIFY(qAbs(out[out.size() - 2] - 0.5f) < 0.01f);
}

void TstEngineRt::master_shouldBeSmoothed()
{
    PortAudioBackend backend;
    backend.setChannelMasterVolume(1.0f);
    loadPlaying(backend, 1.0f);
    render(backend, 2048);
    backend.setChannelMasterVolume(0.0f);
    std::vector<float> out;
    render(backend, 2048, &out);
    float maxStep = 0.0f;
    for (size_t f = 1; f < out.size() / 2; ++f)
        maxStep = std::max(maxStep, std::fabs(out[f * 2] - out[(f - 1) * 2]));
    QVERIFY2(maxStep < 0.002f, qPrintable(QStringLiteral("max step %1").arg(maxStep)));
    QVERIFY(qAbs(out[out.size() - 2]) < 1e-4f);
}

void TstEngineRt::limiter_shouldKeepBusUnderThreshold()
{
    PortAudioBackend backend;
    backend.setChannelMasterVolume(1.0f);
    for (int i = 0; i < 4; ++i) loadPlaying(backend, 1.0f); // 4 × 0,5 = 2,0 en el bus
    std::vector<float> out;
    render(backend, 4096, &out);
    float peak = 0.0f;
    for (float s : out) peak = std::max(peak, std::fabs(s));
    QVERIFY2(peak <= 0.967f, qPrintable(QStringLiteral("peak %1").arg(peak)));

    QSignalSpy reduction(&backend, &IAudioBackend::limiterReductionReady);
    QVERIFY(QMetaObject::invokeMethod(&backend, "onVuTimerTick"));
    QCOMPARE(reduction.count(), 1);
    QVERIFY(reduction.at(0).at(0).toFloat() < -5.0f); // ~ -6,3 dB
}

void TstEngineRt::panLaw_constantPower_shouldKeepCenterAndBoostSides()
{
    PortAudioBackend backend; // potencia constante por defecto
    backend.setChannelMasterVolume(1.0f);
    const int id = loadPlaying(backend, 1.0f);
    std::vector<float> out;
    render(backend, 2048, &out);
    QVERIFY(qAbs(out[out.size() - 2] - 0.5f) < 0.01f); // centro: igual que en 1.0
    QVERIFY(qAbs(out[out.size() - 1] - 0.5f) < 0.01f);

    backend.setVoicePan(id, -1.0f);
    render(backend, 2048, &out);
    QVERIFY(qAbs(out[out.size() - 2] - 0.5f * std::sqrt(2.0f)) < 0.01f);
    QVERIFY(qAbs(out[out.size() - 1]) < 1e-4f);
}

void TstEngineRt::panic_shouldStopAllVoices()
{
    PortAudioBackend backend;
    for (int i = 0; i < 3; ++i) loadPlaying(backend, 0.3f);
    render(backend, 1024);
    backend.panic();
    std::vector<float> out;
    render(backend, 256);
    render(backend, 1024, &out);
    for (float s : out) QCOMPARE(s, 0.0f);
}

void TstEngineRt::voices_shouldBeReclaimed_whileAudioThreadRuns()
{
    // Carga y libera voces mientras otro hilo renderiza sin parar. Con el
    // diseño anterior (mutex y shared_ptr en el callback) la última referencia
    // podía soltarse en el hilo de audio; ahora todo se libera en reclaim().
    PortAudioBackend backend;
    std::atomic<bool> running { true };
    std::thread audio([&]() {
        std::vector<float> buf(256 * 2);
        while (running.load()) backend.renderRoute(buf.data(), 256, false);
    });

    for (int i = 0; i < 200; ++i) {
        const int id = backend.loadSource(m_const);
        QVERIFY(id >= 0);
        backend.playVoice(id, true);
        backend.rampVoiceVolume(id, 0.5f, 0.01, fade::Linear);
        backend.releaseSource(id);
        backend.reclaim();
    }
    running.store(false);
    audio.join();
    backend.reclaim();
    QCOMPARE(backend.pendingReclaims(), 0);
}

void TstEngineRt::largeBlocks_shouldBeRenderedCompletely()
{
    // Más de k_MaxBlockFrames (8.192): antes, lo que pasaba de ahí salía en
    // silencio.
    PortAudioBackend backend;
    backend.setChannelMasterVolume(1.0f);
    loadPlaying(backend, 1.0f);
    std::vector<float> out;
    render(backend, 20000, &out);
    QVERIFY(qAbs(out[19999 * 2] - 0.5f) < 0.01f);
    QVERIFY(qAbs(out[12000 * 2] - 0.5f) < 0.01f);
}

QTEST_GUILESS_MAIN(TstEngineRt)
#include "tst_engine_rt.moc"
