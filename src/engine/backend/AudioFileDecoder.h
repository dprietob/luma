// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

struct DecodedAudio
{
    std::vector<float> samples;
    int sampleRate { 0 };

    [[nodiscard]] std::int64_t frameCount() const
    {
        return static_cast<std::int64_t>(samples.size() / 2);
    }
    [[nodiscard]] bool isEmpty() const { return samples.empty(); }
};

namespace AudioFileDecoder {

// Decodifica el archivo entero a float estéreo intercalado, a su frecuencia
// original.
[[nodiscard]] std::optional<DecodedAudio> decode(const QString& filePath,
                                                 QString* errorOut = nullptr);

// Igual, pero remuestreado a `targetSampleRate` con libsoxr (calidad alta).
// Así el hilo de audio no tiene que convertir frecuencias en tiempo real.
// Con targetSampleRate <= 0 o igual al del archivo no remuestrea.
[[nodiscard]] std::optional<DecodedAudio> decode(const QString& filePath, int targetSampleRate,
                                                 QString* errorOut = nullptr);

// Remuestrea audio estéreo intercalado; devuelve false si libsoxr falla.
[[nodiscard]] bool resample(DecodedAudio& audio, int targetSampleRate, QString* errorOut = nullptr);

[[nodiscard]] int durationMs(const QString& filePath);

}
