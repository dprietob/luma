// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ui/DbScale.h"

#include "dsp/Decibels.h"

#include <QLocale>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace ui {

namespace {
constexpr int k_Segments = static_cast<int>(DbScale::k_Marks.size()) - 1;
constexpr double k_Floor = DbScale::k_Marks.back(); // por debajo: −∞
} // namespace

double DbScale::positionForDb(double db)
{
    if (db >= k_Marks.front()) return 1.0;
    if (db <= k_Floor) return 0.0;
    for (int i = 0; i < k_Segments; ++i) {
        const double hi = k_Marks[static_cast<size_t>(i)];
        const double lo = k_Marks[static_cast<size_t>(i) + 1];
        if (db >= lo) {
            const double t = (db - lo) / (hi - lo);
            return (static_cast<double>(k_Segments - i - 1) + t) / k_Segments;
        }
    }
    return 0.0;
}

double DbScale::dbForPosition(double position)
{
    const double p = std::clamp(position, 0.0, 1.0);
    if (p <= 0.0) return dsp::k_SilenceDb;
    const double scaled = p * k_Segments;
    const int seg = std::min(k_Segments - 1, static_cast<int>(scaled));
    const double t = scaled - seg;
    const double lo = k_Marks[static_cast<size_t>(k_Segments - seg)];
    const double hi = k_Marks[static_cast<size_t>(k_Segments - seg - 1)];
    return lo + (hi - lo) * t;
}

double DbScale::positionForGain(double gain)
{
    return gain <= 0.0 ? 0.0 : positionForDb(20.0 * std::log10(gain));
}

double DbScale::gainForPosition(double position)
{
    if (position <= 0.0) return 0.0;
    return std::pow(10.0, dbForPosition(position) / 20.0);
}

double DbScale::gainToDb(double gain) const { return dsp::gainToDb(static_cast<float>(gain)); }
double DbScale::dbToGain(double db) const { return dsp::dbToGain(static_cast<float>(db)); }

QString DbScale::formatDb(double db, int decimals) const
{
    if (db <= dsp::k_SilenceDb + 0.01) return QStringLiteral("−∞");
    const double rounded = std::round(db * std::pow(10.0, decimals)) / std::pow(10.0, decimals);
    QString text = QLocale().toString(std::fabs(rounded), 'f', decimals);
    if (rounded < 0.0) return QStringLiteral("−") + text; // signo menos tipográfico
    if (rounded > 0.0) return QStringLiteral("+") + text;
    return text;
}

QVariantList DbScale::marks() const
{
    QVariantList out;
    for (const float m : k_Marks) out.append(static_cast<double>(m));
    return out;
}

} // namespace ui
