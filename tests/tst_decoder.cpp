// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "backend/AudioFileDecoder.h"
#include "backend/DecodeService.h"

#include <QDir>
#include <QTemporaryDir>
#include <QtTest>

#include <sndfile.h>

#include <vector>

class TstDecoder : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString writeWav(const QString& name, int sampleRate, int channels, int frames,
                     const std::vector<float>& channelValues = {})
    {
        const QString path = m_dir.filePath(name);
        SF_INFO info {};
        info.samplerate = sampleRate;
        info.channels = channels;
        info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
        SNDFILE* snd = sf_open(path.toLocal8Bit().constData(), SFM_WRITE, &info);
        Q_ASSERT(snd);
        std::vector<float> buf(static_cast<size_t>(frames) * channels);
        for (int f = 0; f < frames; ++f) {
            for (int c = 0; c < channels; ++c) {
                buf[static_cast<size_t>(f) * channels + c] =
                    channelValues.empty() ? (c == 0 ? 0.5f : -0.5f)
                                          : channelValues[static_cast<size_t>(c)];
            }
        }
        sf_writef_float(snd, buf.data(), frames);
        sf_close(snd);
        return path;
    }

private slots:
    void should_decodeStereoWav_preservingChannels();
    void should_upmixMonoWav_toStereo();
    void should_decodeMp3_withNormalizedSamples();
    void should_probeDuration_forWavAndMp3();
    void should_fail_when_fileMissing();
    void should_downmix51_withItuCoefficients();
    void should_downmixQuad_byAveragingSides();
    void should_resampleAndComputeWaveform_when_targetRateDiffers();
    void decodeService_should_deliverAsync_andCache();
    void decodeService_should_reportFailure_when_fileMissing();
    void decodeService_should_deduplicate_concurrentRequests();
};

void TstDecoder::should_decodeStereoWav_preservingChannels()
{
    const QString path = writeWav(QStringLiteral("stereo.wav"), 44100, 2, 500);
    QString err;
    const auto audio = AudioFileDecoder::decode(path, &err);
    QVERIFY2(audio.has_value(), qPrintable(err));
    QCOMPARE(audio->sampleRate, 44100);
    QCOMPARE(audio->frameCount(), static_cast<std::int64_t>(500));
    QVERIFY(qAbs(audio->samples[0] - 0.5f) < 0.01f);
    QVERIFY(qAbs(audio->samples[1] + 0.5f) < 0.01f);
}

void TstDecoder::should_upmixMonoWav_toStereo()
{
    const QString path = writeWav(QStringLiteral("mono.wav"), 22050, 1, 200);
    const auto audio = AudioFileDecoder::decode(path);
    QVERIFY(audio.has_value());
    QCOMPARE(audio->sampleRate, 22050);
    QCOMPARE(audio->frameCount(), static_cast<std::int64_t>(200));
    QCOMPARE(audio->samples[0], audio->samples[1]);
}

void TstDecoder::should_decodeMp3_withNormalizedSamples()
{
    const QString path = QStringLiteral(FIXTURES_DIR "/sine440.mp3");
    QString err;
    const auto audio = AudioFileDecoder::decode(path, &err);
    QVERIFY2(audio.has_value(), qPrintable(err));
    QCOMPARE(audio->sampleRate, 44100);

    const double seconds = static_cast<double>(audio->frameCount()) / audio->sampleRate;
    QVERIFY2(seconds > 2.0 && seconds < 4.0, qPrintable(QStringLiteral("dur=%1s").arg(seconds)));

    float peak = 0.0f;
    for (float s : audio->samples) peak = std::max(peak, std::fabs(s));
    QVERIFY2(peak <= 1.0f, qPrintable(QStringLiteral("peak=%1 (fuera de rango)").arg(peak)));
    QVERIFY2(peak > 0.3f && peak < 0.7f,
             qPrintable(QStringLiteral("peak=%1 (esperado ~0.5)").arg(peak)));
}

void TstDecoder::should_probeDuration_forWavAndMp3()
{
    const QString wav = writeWav(QStringLiteral("onesec.wav"), 44100, 2, 44100);
    QCOMPARE(AudioFileDecoder::durationMs(wav), 1000);

    const int mp3Ms = AudioFileDecoder::durationMs(QStringLiteral(FIXTURES_DIR "/sine440.mp3"));
    QVERIFY2(mp3Ms > 2000 && mp3Ms < 4000, qPrintable(QStringLiteral("mp3Ms=%1").arg(mp3Ms)));

    QCOMPARE(AudioFileDecoder::durationMs(m_dir.filePath("nope.wav")), 0);
}

void TstDecoder::should_fail_when_fileMissing()
{
    QString err;
    const auto audio = AudioFileDecoder::decode(m_dir.filePath("nope.wav"), &err);
    QVERIFY(!audio.has_value());
    QVERIFY(!err.isEmpty());
}

void TstDecoder::should_downmix51_withItuCoefficients()
{
    // L, R, C, LFE, Ls, Rs: el LFE se descarta y el centro y los surround
    // entran a -3 dB; el resultado se normaliza para no saturar.
    const QString path = writeWav(QStringLiteral("surround.wav"), 48000, 6, 256,
                                  { 0.5f, 0.0f, 0.4f, 0.9f, 0.2f, 0.0f });
    QString err;
    const auto audio = AudioFileDecoder::decode(path, &err);
    QVERIFY2(audio.has_value(), qPrintable(err));
    constexpr float c = 0.70710678f;
    constexpr float norm = 1.0f / (1.0f + 2.0f * c);
    QVERIFY(qAbs(audio->samples[0] - (0.5f + c * 0.4f + c * 0.2f) * norm) < 0.005f);
    QVERIFY(qAbs(audio->samples[1] - (c * 0.4f) * norm) < 0.005f);
}

void TstDecoder::should_downmixQuad_byAveragingSides()
{
    // Canales pares a la izquierda, impares a la derecha, promediados.
    const QString path =
        writeWav(QStringLiteral("quad.wav"), 48000, 4, 256, { 0.6f, 0.1f, 0.2f, 0.3f });
    QString err;
    const auto audio = AudioFileDecoder::decode(path, &err);
    QVERIFY2(audio.has_value(), qPrintable(err));
    QVERIFY(qAbs(audio->samples[0] - 0.4f) < 0.005f);
    QVERIFY(qAbs(audio->samples[1] - 0.2f) < 0.005f);
}

void TstDecoder::should_resampleAndComputeWaveform_when_targetRateDiffers()
{
    const QString path = writeWav(QStringLiteral("rate.wav"), 44100, 2, 44100);
    QString err;
    QVector<double> progress;
    const auto audio =
        AudioFileDecoder::decode(path, 48000, &err, [&](double p) { progress.append(p); });
    QVERIFY2(audio.has_value(), qPrintable(err));
    QCOMPARE(audio->sampleRate, 48000);
    QVERIFY(qAbs(audio->frameCount() - 48000) <= 2);
    QCOMPARE(static_cast<int>(audio->waveform.size()), DecodedAudio::k_WaveformBuckets);
    QVERIFY(qAbs(audio->waveform[256] - 0.5f) < 0.02f);
    QVERIFY(!progress.isEmpty());
    QCOMPARE(progress.last(), 1.0);
    QVERIFY(std::is_sorted(progress.cbegin(), progress.cend()));
}

void TstDecoder::decodeService_should_deliverAsync_andCache()
{
    DecodeService service;
    const QString path = writeWav(QStringLiteral("async.wav"), 48000, 2, 4800);
    QVERIFY(!service.cached(path, 48000));

    DecodeService::Audio result;
    bool called = false;
    service.decodeAsync(path, 48000, [&](const DecodeService::Audio& audio, const QString&) {
        result = audio;
        called = true;
    });
    QVERIFY(!called); // nunca se llama de forma síncrona
    QTRY_VERIFY(called);
    QVERIFY(result);
    QCOMPARE(result->frameCount(), static_cast<std::int64_t>(4800));
    QCOMPARE(service.cached(path, 48000), result);
    QCOMPARE(service.pendingJobs(), 0);

    // Con la caché llena, la respuesta sigue siendo asíncrona y es el mismo audio.
    DecodeService::Audio again;
    service.decodeAsync(path, 48000,
                        [&](const DecodeService::Audio& audio, const QString&) { again = audio; });
    QVERIFY(!again);
    QTRY_COMPARE(again, result);
}

void TstDecoder::decodeService_should_reportFailure_when_fileMissing()
{
    DecodeService service;
    bool called = false;
    QString error;
    DecodeService::Audio result;
    service.decodeAsync(m_dir.filePath(QStringLiteral("nope.wav")), 48000,
                        [&](const DecodeService::Audio& audio, const QString& e) {
                            result = audio;
                            error = e;
                            called = true;
                        });
    QTRY_VERIFY(called);
    QVERIFY(!result);
    QVERIFY(!error.isEmpty());
}

void TstDecoder::decodeService_should_deduplicate_concurrentRequests()
{
    DecodeService service;
    service.setCacheBytes(0); // sin caché: solo la deduplicación evita el segundo trabajo
    const QString path = writeWav(QStringLiteral("dedup.wav"), 48000, 2, 48000);

    QList<DecodeService::Audio> results;
    const auto collect = [&](const DecodeService::Audio& audio, const QString&) {
        results.append(audio);
    };
    service.decodeAsync(path, 48000, collect);
    service.decodeAsync(path, 48000, collect);
    QCOMPARE(service.pendingJobs(), 1);

    QTRY_COMPARE(results.size(), 2);
    QVERIFY(results.at(0));
    QCOMPARE(results.at(0), results.at(1)); // el mismo buffer para los dos
    QCOMPARE(service.pendingJobs(), 0);
    QVERIFY(!service.cached(path, 48000));
}

QTEST_MAIN(TstDecoder)
#include "tst_decoder.moc"
