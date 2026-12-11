// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Curvas de fundido, idénticas a las de src/qml2/style/FadeModes.qml (los
// índices son los que se guardan en el proyecto como fadeMode). Devuelven la
// fracción recorrida (0..1, puede salirse un poco en la curva Bézier) para un
// tiempo normalizado t en 0..1. Sin reservas ni bloqueos: aptas para el hilo
// de audio.

#include <algorithm>
#include <cmath>

namespace fade {

enum Mode : int {
    Linear = 0,
    Ease = 1,       // InOutQuad
    EaseIn = 2,     // InQuad
    EaseOut = 3,    // OutQuad
    EaseInOut = 4,  // InOutCubic
    CubicBezier = 5 // (0.68, -0.55, 0.27, 1.55)
};

inline double cubicBezierY(double x1, double y1, double x2, double y2, double x)
{
    const auto bx = [&](double u) {
        const double v = 1.0 - u;
        return 3.0 * v * v * u * x1 + 3.0 * v * u * u * x2 + u * u * u;
    };
    const auto by = [&](double u) {
        const double v = 1.0 - u;
        return 3.0 * v * v * u * y1 + 3.0 * v * u * u * y2 + u * u * u;
    };
    double lo = 0.0;
    double hi = 1.0;
    double u = x;
    for (int i = 0; i < 24; ++i) {
        u = (lo + hi) / 2.0;
        const double xu = bx(u);
        if (std::fabs(xu - x) < 0.0005) break;
        if (xu < x)
            lo = u;
        else
            hi = u;
    }
    return by(u);
}

inline double sample(int mode, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    switch (mode) {
    case Ease: return t < 0.5 ? 2.0 * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0;
    case EaseIn: return t * t;
    case EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
    case EaseInOut: return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
    case CubicBezier: return cubicBezierY(0.68, -0.55, 0.27, 1.55, t);
    default: return t;
    }
}

}
