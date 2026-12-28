// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Generación de audio sintético para tests y benchmarks. Escribe WAV PCM de 16
// bits con libsndfile por bloques, así que un archivo de una hora se genera en
// segundos y sin reservar toda la señal en memoria.

#include <QString>

#include <sndfile.h>

#include <cmath>
#include <vector>

namespace testaudio {

// Tono de `frequency` Hz con un poco de ruido determinista, para que los
// efectos (EQ, distorsión, reverb) trabajen con una señal con contenido.
inline bool writeToneWav(const QString& path, double seconds, int sampleRate = 44100,
                         int channels = 2, double frequency = 440.0, float amplitude = 0.5f)
{
    SF_INFO info {};
    info.samplerate = sampleRate;
    info.channels = channels;
    info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
    SNDFILE* snd = sf_open(path.toLocal8Bit().constData(), SFM_WRITE, &info);
    if (!snd) return false;

    constexpr sf_count_t k_Block = 4096;
    std::vector<float> block(static_cast<size_t>(k_Block) * static_cast<size_t>(channels));
    const auto totalFrames = static_cast<sf_count_t>(seconds * sampleRate);
    const double step = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
    unsigned int noise = 12345u;
    for (sf_count_t done = 0; done < totalFrames; done += k_Block) {
        const sf_count_t n = std::min(k_Block, totalFrames - done);
        for (sf_count_t f = 0; f < n; ++f) {
            noise = noise * 1664525u + 1013904223u;
            const float jitter = (static_cast<float>(noise >> 9) / 8388608.0f - 0.5f) * 0.05f;
            const float v =
                amplitude * static_cast<float>(std::sin(step * static_cast<double>(done + f))) +
                jitter;
            for (int c = 0; c < channels; ++c) block[static_cast<size_t>(f * channels + c)] = v;
        }
        sf_writef_float(snd, block.data(), n);
    }
    sf_close(snd);
    return true;
}

}
