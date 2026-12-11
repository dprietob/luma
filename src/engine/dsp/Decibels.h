// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Conversión entre ganancia lineal y decibelios. Es el único sitio donde se
// hace: los faders, los medidores, los comandos y la mesa física usan estas
// funciones para que todos hablen la misma escala.

#include <algorithm>
#include <cmath>

namespace dsp {

// Por debajo de este valor se considera silencio (−∞ dB). QML no maneja bien
// el infinito, así que las propiedades exponen este suelo en su lugar.
inline constexpr float k_SilenceDb = -100.0f;
// Tope de los faders de canal y master: +6 dB (ganancia ×1,995).
inline constexpr float k_MaxFaderDb = 6.0f;

[[nodiscard]] inline float gainToDb(float gain)
{
    if (!(gain > 0.0f)) return k_SilenceDb;
    return std::max(k_SilenceDb, 20.0f * std::log10(gain));
}

[[nodiscard]] inline float dbToGain(float db)
{
    if (db <= k_SilenceDb) return 0.0f;
    return std::pow(10.0f, db / 20.0f);
}

[[nodiscard]] inline float maxFaderGain() { return dbToGain(k_MaxFaderDb); }

} // namespace dsp
