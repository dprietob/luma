// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ui/DbScale.h"

#include "dsp/Decibels.h"
#include "dsp/FaderLaw.h"

#include <QLocale>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace ui {

double DbScale::positionForDb(double db) { return dsp::fader::positionForDb(db); }
double DbScale::dbForPosition(double position) { return dsp::fader::dbForPosition(position); }
double DbScale::positionForGain(double gain) { return dsp::fader::positionForGain(gain); }
double DbScale::gainForPosition(double position) { return dsp::fader::gainForPosition(position); }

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
