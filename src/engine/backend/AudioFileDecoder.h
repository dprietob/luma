// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <limits>
#include <vector>

struct DecodedAudio
{
    std::vector<float> samples; // estéreo intercalado
    int sampleRate { 0 };
    // Picos precalculados para la forma de onda (k_WaveformBuckets valores),
    // calculados al decodificar, fuera del hilo de la interfaz.
    std::vector<float> waveform;
    // Sonoridad integrada (BS.1770) medida al decodificar; NaN si no se ha medido.
    double loudnessLufs { std::numeric_limits<double>::quiet_NaN() };

    static constexpr int k_WaveformBuckets = 512;

    [[nodiscard]] std::int64_t frameCount() const
    {
        return static_cast<std::int64_t>(samples.size() / 2);
    }
    [[nodiscard]] bool isEmpty() const { return samples.empty(); }
};

namespace AudioFileDecoder {

// Progreso de 0 a 1. Se llama desde el hilo que decodifica.
using Progress = std::function<void(double)>;

// Decodifica el archivo entero a float estéreo intercalado, a su frecuencia
// original. Los archivos de más de dos canales se mezclan a estéreo.
[[nodiscard]] std::optional<DecodedAudio> decode(const QString& filePath,
                                                 QString* errorOut = nullptr);

// Igual, pero remuestreado a `targetSampleRate` con libsoxr (calidad alta) y
// con la forma de onda precalculada. Así el hilo de audio no convierte
// frecuencias en tiempo real. Con targetSampleRate <= 0 no remuestrea.
[[nodiscard]] std::optional<DecodedAudio> decode(const QString& filePath, int targetSampleRate,
                                                 QString* errorOut = nullptr,
                                                 const Progress& progress = {});

// Remuestrea audio estéreo intercalado; devuelve false si libsoxr falla.
[[nodiscard]] bool resample(DecodedAudio& audio, int targetSampleRate, QString* errorOut = nullptr);
[[nodiscard]] bool resample(DecodedAudio& audio, int targetSampleRate, QString* errorOut,
                            const Progress& progress);

// Picos por tramo (máximo absoluto de ambos canales) de `buckets` tramos.
[[nodiscard]] std::vector<float> computeWaveform(const DecodedAudio& audio, int buckets);

// Duración en milisegundos sin decodificar el archivo. En MP3 usa la cabecera
// Xing/Info/VBRI o el tamaño y la tasa de bits, sin recorrer el archivo.
[[nodiscard]] int durationMs(const QString& filePath);

}
