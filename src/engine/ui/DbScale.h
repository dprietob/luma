// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Escala de los faders y medidores: las marcas +6, 0, −6, −12, −24, −48 y −∞
// quedan a la misma distancia (como en las mesas), así que el fader tiene más
// recorrido donde importa (alrededor de 0 dB). Posición 0 = −∞, 1 = +6 dB.
// El fader y el medidor usan la misma función: sus marcas coinciden.

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <array>

namespace ui {

class DbScale final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static constexpr std::array<float, 7> k_Marks { 6.0f,   0.0f,   -6.0f, -12.0f,
                                                    -24.0f, -48.0f, -96.0f };

    using QObject::QObject;

    [[nodiscard]] static double positionForDb(double db);
    [[nodiscard]] static double dbForPosition(double position);
    [[nodiscard]] static double positionForGain(double gain);
    [[nodiscard]] static double gainForPosition(double position);

    // Para QML (etiquetas de escala y texto).
    Q_INVOKABLE double position(double db) const { return positionForDb(db); }
    Q_INVOKABLE double toPosition(double gain) const { return positionForGain(gain); }
    Q_INVOKABLE double fromPosition(double position) const { return gainForPosition(position); }
    Q_INVOKABLE double gainToDb(double gain) const;
    Q_INVOKABLE double dbToGain(double db) const;
    // "−12,0", "+3,5", "−∞" con la coma decimal del idioma.
    Q_INVOKABLE QString formatDb(double db, int decimals = 1) const;
    Q_INVOKABLE QVariantList marks() const;
};

} // namespace ui
