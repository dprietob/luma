// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AudioFileDecoder.h"

#include "dsp/Loudness.h"

#include <QFileInfo>
#include <QLoggingCategory>

#include <sndfile.h>
#include <mpg123.h>
#include <soxr.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

Q_LOGGING_CATEGORY(lcDecoder, "luma.audio.decoder")

namespace {

// Reparto del progreso: decodificar es la mayor parte; remuestrear y calcular
// la forma de onda, el resto.
constexpr double k_DecodeShare = 0.85;

// libsndfile escribe el texto del último error en un búfer global: dos
// sf_open() que fallan a la vez desde hilos distintos (sondeo de duraciones y
// decodificación) compiten por él. Se abre de uno en uno; la lectura posterior
// de cada archivo sigue siendo en paralelo.
SNDFILE* openSndfile(const QString& path, SF_INFO* info, QString* errorOut)
{
    static std::mutex openMutex;
    const std::lock_guard<std::mutex> lock(openMutex);
    SNDFILE* snd = sf_open(path.toLocal8Bit().constData(), SFM_READ, info);
    if (!snd && errorOut) *errorOut = QString::fromUtf8(sf_strerror(nullptr));
    return snd;
}

void ensureMpg123Initialized()
{
    static std::once_flag flag;
    std::call_once(flag, []() { mpg123_init(); });
}

void report(const AudioFileDecoder::Progress& progress, double value)
{
    if (progress) progress(std::clamp(value, 0.0, 1.0));
}

// Mezcla `channels` canales a estéreo. 5.1 (L R C LFE Ls Rs) con los
// coeficientes ITU, normalizado para no saturar; otros formatos de más de dos
// canales reparten canales pares a la izquierda e impares a la derecha.
void appendAsStereo(DecodedAudio& out, const float* frames, std::int64_t frameCount, int channels)
{
    const size_t base = out.samples.size();
    out.samples.resize(base + static_cast<size_t>(frameCount) * 2);
    float* dst = out.samples.data() + base;

    if (channels == 1) {
        for (std::int64_t f = 0; f < frameCount; ++f) dst[f * 2] = dst[f * 2 + 1] = frames[f];
        return;
    }
    if (channels == 2) {
        std::memcpy(dst, frames, static_cast<size_t>(frameCount) * 2 * sizeof(float));
        return;
    }
    if (channels == 6) {
        constexpr float k_Center = 0.70710678f;
        constexpr float k_Norm = 1.0f / (1.0f + 2.0f * k_Center);
        for (std::int64_t f = 0; f < frameCount; ++f) {
            const float* in = frames + f * 6;
            dst[f * 2] = (in[0] + k_Center * in[2] + k_Center * in[4]) * k_Norm;
            dst[f * 2 + 1] = (in[1] + k_Center * in[2] + k_Center * in[5]) * k_Norm;
        }
        return;
    }
    const int leftCount = (channels + 1) / 2;
    const int rightCount = channels / 2;
    for (std::int64_t f = 0; f < frameCount; ++f) {
        const float* in = frames + f * channels;
        float l = 0.0f;
        float r = 0.0f;
        for (int c = 0; c < channels; ++c) (c % 2 == 0 ? l : r) += in[c];
        dst[f * 2] = l / static_cast<float>(leftCount);
        dst[f * 2 + 1] = r / static_cast<float>(rightCount);
    }
}

std::optional<DecodedAudio> decodeWithSndfile(const QString& path, QString* errorOut,
                                              const AudioFileDecoder::Progress& progress)
{
    SF_INFO info {};
    SNDFILE* snd = openSndfile(path, &info, errorOut);
    if (!snd) return std::nullopt;

    DecodedAudio out;
    out.sampleRate = info.samplerate;
    const int channels = std::max(1, info.channels);
    if (info.frames > 0) out.samples.reserve(static_cast<size_t>(info.frames) * 2);

    constexpr sf_count_t k_BlockFrames = 8192;
    std::vector<float> block(static_cast<size_t>(k_BlockFrames) * static_cast<size_t>(channels));
    sf_count_t read = 0;
    sf_count_t total = 0;
    int ticks = 0;
    while ((read = sf_readf_float(snd, block.data(), k_BlockFrames)) > 0) {
        appendAsStereo(out, block.data(), read, channels);
        total += read;
        if (info.frames > 0 && (++ticks % 32) == 0)
            report(progress,
                   k_DecodeShare * static_cast<double>(total) / static_cast<double>(info.frames));
    }
    sf_close(snd);

    if (out.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("file has no audio samples");
        return std::nullopt;
    }
    qCDebug(lcDecoder) << "sndfile decoded" << out.frameCount() << "frames @" << out.sampleRate
                       << "Hz from" << path;
    return out;
}

std::optional<DecodedAudio> decodeWithMpg123(const QString& path, QString* errorOut,
                                             const AudioFileDecoder::Progress& progress)
{
    ensureMpg123Initialized();

    int err = MPG123_OK;
    mpg123_handle* mh = mpg123_new(nullptr, &err);
    if (!mh) {
        if (errorOut) *errorOut = QString::fromUtf8(mpg123_plain_strerror(err));
        return std::nullopt;
    }
    const auto fail = [&](const QString& message) {
        if (errorOut) *errorOut = message;
        mpg123_close(mh);
        mpg123_delete(mh);
        return std::nullopt;
    };

    if (mpg123_open(mh, path.toLocal8Bit().constData()) != MPG123_OK) {
        if (errorOut) *errorOut = QString::fromUtf8(mpg123_strerror(mh));
        mpg123_delete(mh);
        return std::nullopt;
    }

    long rate = 0;
    int channels = 0;
    int encoding = 0;
    if (mpg123_getformat(mh, &rate, &channels, &encoding) != MPG123_OK)
        return fail(QString::fromUtf8(mpg123_strerror(mh)));

    // Salida S16 estéreo: la ruta FLOAT_32 de algunas builds de mpg123 entrega
    // la mitad de frames (comprobado con la libmpg123 de Ubuntu 24.04).
    mpg123_format_none(mh);
    if (mpg123_format(mh, rate, MPG123_STEREO, MPG123_ENC_SIGNED_16) != MPG123_OK)
        return fail(QString::fromUtf8(mpg123_strerror(mh)));

    DecodedAudio out;
    out.sampleRate = static_cast<int>(rate);
    const off_t estimatedFrames = mpg123_length(mh); // estimación sin recorrer el archivo
    if (estimatedFrames > 0) out.samples.reserve(static_cast<size_t>(estimatedFrames) * 2 + 4096);

    constexpr float k_Int16ToFloat = 1.0f / 32768.0f;
    const size_t blockBytes = mpg123_outblock(mh);
    std::vector<unsigned char> block(blockBytes);
    size_t done = 0;
    int ret = MPG123_OK;
    int ticks = 0;
    do {
        ret = mpg123_read(mh, block.data(), block.size(), &done);
        const size_t sampleCount = done / sizeof(std::int16_t);
        if (sampleCount > 0) {
            const size_t base = out.samples.size();
            out.samples.resize(base + sampleCount);
            std::int16_t pcm = 0;
            for (size_t i = 0; i < sampleCount; ++i) {
                std::memcpy(&pcm, block.data() + i * sizeof(std::int16_t), sizeof(std::int16_t));
                out.samples[base + i] = static_cast<float>(pcm) * k_Int16ToFloat;
            }
        }
        if (estimatedFrames > 0 && (++ticks % 64) == 0)
            report(progress,
                   k_DecodeShare * std::min(1.0, static_cast<double>(out.frameCount()) /
                                                     static_cast<double>(estimatedFrames)));
    } while (ret == MPG123_OK);

    mpg123_close(mh);
    mpg123_delete(mh);

    if (ret != MPG123_DONE) {
        qCWarning(lcDecoder) << "mpg123 stopped early on" << path << "code" << ret;
    }
    if (out.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("MP3 has no decodable samples");
        return std::nullopt;
    }
    out.samples.shrink_to_fit();
    qCDebug(lcDecoder) << "mpg123 decoded" << out.frameCount() << "frames @" << out.sampleRate
                       << "Hz from" << path;
    return out;
}

std::optional<DecodedAudio> decodeAny(const QString& filePath, QString* errorOut,
                                      const AudioFileDecoder::Progress& progress)
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (suffix == QLatin1String("mp3")) return decodeWithMpg123(filePath, errorOut, progress);
    return decodeWithSndfile(filePath, errorOut, progress);
}

}

namespace AudioFileDecoder {

std::optional<DecodedAudio> decode(const QString& filePath, QString* errorOut)
{
    return decodeAny(filePath, errorOut, {});
}

bool resample(DecodedAudio& audio, int targetSampleRate, QString* errorOut)
{
    return resample(audio, targetSampleRate, errorOut, {});
}

bool resample(DecodedAudio& audio, int targetSampleRate, QString* errorOut,
              const Progress& progress)
{
    if (targetSampleRate <= 0 || audio.sampleRate <= 0 || audio.sampleRate == targetSampleRate ||
        audio.isEmpty())
        return true;

    const double ratio = static_cast<double>(targetSampleRate) / audio.sampleRate;
    const size_t inFrames = static_cast<size_t>(audio.frameCount());
    const size_t outCapacity =
        static_cast<size_t>(std::ceil(static_cast<double>(inFrames) * ratio)) + 64;
    std::vector<float> out(outCapacity * 2);

    // Por bloques con soxr_process(): soxr_oneshot() procesa todo de una vez y
    // hace crecer su FIFO interna a base de realloc; en un hilo de trabajo eso
    // fragmentaba la arena de malloc hasta varios GB con una pista de 10 min.
    const soxr_io_spec_t io = soxr_io_spec(SOXR_FLOAT32_I, SOXR_FLOAT32_I);
    const soxr_quality_spec_t quality = soxr_quality_spec(SOXR_HQ, 0);
    soxr_error_t err = nullptr;
    soxr_t soxr = soxr_create(audio.sampleRate, targetSampleRate, 2, &err, &io, &quality, nullptr);
    if (!soxr || err) {
        if (errorOut)
            *errorOut = QStringLiteral("resampling failed: %1").arg(QString::fromUtf8(err));
        if (soxr) soxr_delete(soxr);
        return false;
    }

    constexpr size_t k_ChunkFrames = 65536;
    size_t inPos = 0;
    size_t outPos = 0;
    int ticks = 0;
    while (!err && inPos < inFrames) {
        const size_t chunk = std::min(k_ChunkFrames, inFrames - inPos);
        size_t inDone = 0;
        size_t outDone = 0;
        err = soxr_process(soxr, audio.samples.data() + inPos * 2, chunk, &inDone,
                           out.data() + outPos * 2, outCapacity - outPos, &outDone);
        inPos += inDone;
        outPos += outDone;
        if (inDone == 0 && outDone == 0) break; // salida llena: no debería ocurrir
        if ((++ticks % 16) == 0)
            report(progress, k_DecodeShare + (1.0 - k_DecodeShare) * 0.95 *
                                                 static_cast<double>(inPos) /
                                                 static_cast<double>(inFrames));
    }
    // Vaciado: entrada nula hasta que soxr no entrega más.
    for (size_t outDone = 1; !err && outDone > 0 && outPos < outCapacity;) {
        outDone = 0;
        err = soxr_process(soxr, nullptr, 0, nullptr, out.data() + outPos * 2, outCapacity - outPos,
                           &outDone);
        outPos += outDone;
    }
    soxr_delete(soxr);
    if (err) {
        if (errorOut)
            *errorOut = QStringLiteral("resampling failed: %1").arg(QString::fromUtf8(err));
        return false;
    }

    out.resize(outPos * 2);
    out.shrink_to_fit();
    audio.samples = std::move(out);
    audio.sampleRate = targetSampleRate;
    return true;
}

std::vector<float> computeWaveform(const DecodedAudio& audio, int buckets)
{
    std::vector<float> peaks;
    const std::int64_t frames = audio.frameCount();
    if (buckets <= 0 || frames <= 0) return peaks;
    peaks.reserve(static_cast<size_t>(buckets));
    const float* s = audio.samples.data();
    for (int b = 0; b < buckets; ++b) {
        const std::int64_t f0 = frames * b / buckets;
        const std::int64_t f1 = std::max(f0 + 1, frames * (b + 1) / buckets);
        float peak = 0.0f;
        for (std::int64_t f = f0; f < f1 && f < frames; ++f)
            peak = std::max(peak, std::max(std::fabs(s[f * 2]), std::fabs(s[f * 2 + 1])));
        peaks.push_back(peak);
    }
    return peaks;
}

std::optional<DecodedAudio> decode(const QString& filePath, int targetSampleRate, QString* errorOut,
                                   const Progress& progress)
{
    std::optional<DecodedAudio> audio = decodeAny(filePath, errorOut, progress);
    if (!audio) return audio;
    report(progress, k_DecodeShare);
    const int sourceRate = audio->sampleRate;
    if (!resample(*audio, targetSampleRate, errorOut, progress)) return std::nullopt;
    if (sourceRate != audio->sampleRate)
        qCDebug(lcDecoder) << "resampled" << filePath << "from" << sourceRate << "to"
                           << audio->sampleRate << "Hz";
    audio->waveform = computeWaveform(*audio, DecodedAudio::k_WaveformBuckets);
    audio->loudnessLufs =
        dsp::integratedLoudness(audio->samples.data(), audio->frameCount(), audio->sampleRate);
    report(progress, 1.0);
    return audio;
}

int durationMs(const QString& filePath)
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (suffix == QLatin1String("mp3")) {
        ensureMpg123Initialized();
        int err = MPG123_OK;
        mpg123_handle* mh = mpg123_new(nullptr, &err);
        if (!mh) return 0;
        int ms = 0;
        if (mpg123_open(mh, filePath.toLocal8Bit().constData()) == MPG123_OK) {
            long rate = 0;
            int channels = 0;
            int encoding = 0;
            mpg123_getformat(mh, &rate, &channels, &encoding);
            // mpg123_scan() recorre las cabeceras de frame (sin decodificar): la
            // estimación sin escaneo falla en archivos sin cabecera Xing/Info. El
            // sondeo ya se ejecuta en segundo plano (TrackLibrary), así que el coste
            // no bloquea la UI.
            mpg123_scan(mh);
            const off_t frames = mpg123_length(mh);
            if (rate > 0 && frames > 0) ms = static_cast<int>(frames * 1000 / rate);
            mpg123_close(mh);
        }
        mpg123_delete(mh);
        return ms;
    }

    SF_INFO info {};
    SNDFILE* snd = openSndfile(filePath, &info, nullptr);
    if (!snd) return 0;
    const int ms =
        (info.samplerate > 0) ? static_cast<int>(info.frames * 1000 / info.samplerate) : 0;
    sf_close(snd);
    return ms;
}

}
