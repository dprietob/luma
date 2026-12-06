// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Limitador de picos con anticipación para el master.
//
// Retrasa la señal `lookahead` muestras y calcula la ganancia necesaria para
// que ninguna muestra supere el umbral antes de que llegue a la salida, con
// ataque suave dentro de la ventana y liberación exponencial. Sustituye al
// recorte duro a ±1, que distorsiona cuando se suman varios canales altos.
// Toda la memoria se reserva en prepare(); process() es apto para tiempo real.

#include <vector>

namespace dsp {

class Limiter
{
public:
    void prepare(int sampleRate, float lookaheadMs = 1.0f, float releaseMs = 100.0f,
                 float thresholdDb = -0.3f);
    void reset();
    void process(float* interleavedStereo, int frames);

    // Menor ganancia aplicada en el último bloque, en dB (0 = sin reducción).
    [[nodiscard]] float lastReductionDb() const { return m_lastReductionDb; }
    [[nodiscard]] int latencyFrames() const { return m_lookahead; }

private:
    std::vector<float> m_delay;  // estéreo intercalado, m_lookahead frames
    std::vector<float> m_window; // ganancia requerida de cada frame en la ventana
    int m_lookahead { 0 };
    int m_delayPos { 0 };
    int m_winPos { 0 };
    float m_threshold { 0.966f };
    float m_gain { 1.0f };
    float m_attackCoef { 0.0f };
    float m_releaseCoef { 0.0f };
    float m_lastReductionDb { 0.0f };
};

}
