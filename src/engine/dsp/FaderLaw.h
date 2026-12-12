// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Recorrido de los faders: las marcas +6, 0, −6, −12, −24, −48 y −∞ quedan a
// la misma distancia (como en las mesas), así que el fader tiene más recorrido
// alrededor de 0 dB. Posición 0 = −∞, 1 = +6 dB. La usan los faders de la
// interfaz (ui::DbScale), el control MIDI y la mesa física: un mismo gesto da
// el mismo volumen venga de donde venga.

#include "dsp/Decibels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dsp::fader {

inline constexpr std::array<float, 7> k_Marks { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -48.0f, -96.0f };

namespace detail {
inline constexpr int k_Segments = static_cast<int>(k_Marks.size()) - 1;
inline constexpr double k_Floor = k_Marks.back(); // por debajo: −∞
} // namespace detail

[[nodiscard]] inline double positionForDb(double db)
{
    using namespace detail;
    if (db >= k_Marks.front()) return 1.0;
    if (db <= k_Floor) return 0.0;
    for (int i = 0; i < k_Segments; ++i) {
        const double hi = k_Marks[static_cast<std::size_t>(i)];
        const double lo = k_Marks[static_cast<std::size_t>(i) + 1];
        if (db >= lo) {
            const double t = (db - lo) / (hi - lo);
            return (static_cast<double>(k_Segments - i - 1) + t) / k_Segments;
        }
    }
    return 0.0;
}

[[nodiscard]] inline double dbForPosition(double position)
{
    using namespace detail;
    const double p = std::clamp(position, 0.0, 1.0);
    if (p <= 0.0) return k_SilenceDb;
    const double scaled = p * k_Segments;
    const int seg = std::min(k_Segments - 1, static_cast<int>(scaled));
    const double t = scaled - seg;
    const double lo = k_Marks[static_cast<std::size_t>(k_Segments - seg)];
    const double hi = k_Marks[static_cast<std::size_t>(k_Segments - seg - 1)];
    return lo + (hi - lo) * t;
}

[[nodiscard]] inline double positionForGain(double gain)
{
    return gain <= 0.0 ? 0.0 : positionForDb(20.0 * std::log10(gain));
}

[[nodiscard]] inline double gainForPosition(double position)
{
    if (position <= 0.0) return 0.0;
    return std::pow(10.0, dbForPosition(position) / 20.0);
}

} // namespace dsp::fader
