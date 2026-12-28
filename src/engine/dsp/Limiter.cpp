// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "Limiter.h"

#include <algorithm>
#include <cmath>

namespace dsp {

void Limiter::prepare(int sampleRate, float lookaheadMs, float releaseMs, float thresholdDb)
{
    const int rate = sampleRate > 0 ? sampleRate : 48000;
    m_lookahead = std::max(1, static_cast<int>(std::lround(rate * lookaheadMs / 1000.0f)));
    m_delay.assign(static_cast<size_t>(m_lookahead) * 2, 0.0f);
    m_window.assign(static_cast<size_t>(m_lookahead) + 1, 1.0f);
    m_threshold = std::pow(10.0f, thresholdDb / 20.0f);
    // Ataque: alcanza la ganancia necesaria dentro de la ventana de anticipación.
    m_attackCoef = 1.0f - std::exp(-5.0f / static_cast<float>(m_lookahead));
    m_releaseCoef = 1.0f - std::exp(-1.0f / (rate * releaseMs / 1000.0f));
    reset();
}

void Limiter::reset()
{
    std::fill(m_delay.begin(), m_delay.end(), 0.0f);
    std::fill(m_window.begin(), m_window.end(), 1.0f);
    m_delayPos = 0;
    m_winPos = 0;
    m_gain = 1.0f;
    m_lastReductionDb = 0.0f;
}

void Limiter::process(float* interleavedStereo, int frames)
{
    if (m_lookahead <= 0) return;
    const int windowSize = static_cast<int>(m_window.size());
    float minGain = 1.0f;

    for (int n = 0; n < frames; ++n) {
        const float inL = interleavedStereo[n * 2];
        const float inR = interleavedStereo[n * 2 + 1];
        const float peak = std::max(std::fabs(inL), std::fabs(inR));
        const float required = peak > m_threshold ? m_threshold / peak : 1.0f;

        // Ventana con la ganancia que necesita la entrada actual y las
        // m_lookahead anteriores; la más antigua es la que sale ahora.
        m_window[static_cast<size_t>(m_winPos)] = required;
        m_winPos = (m_winPos + 1) % windowSize;
        float target = 1.0f;
        for (const float g : m_window) target = std::min(target, g);

        if (target < m_gain)
            m_gain += (target - m_gain) * m_attackCoef;
        else
            m_gain += (target - m_gain) * m_releaseCoef;

        const size_t d = static_cast<size_t>(m_delayPos) * 2;
        const float outL = m_delay[d];
        const float outR = m_delay[d + 1];
        m_delay[d] = inL;
        m_delay[d + 1] = inR;
        m_delayPos = (m_delayPos + 1) % m_lookahead;

        // El ataque suavizado puede quedarse corto en un transitorio muy
        // brusco: la ganancia nunca supera la que necesita la muestra que sale.
        const float outPeak = std::max(std::fabs(outL), std::fabs(outR));
        float g = m_gain;
        if (outPeak * g > m_threshold) g = m_threshold / outPeak;

        interleavedStereo[n * 2] = outL * g;
        interleavedStereo[n * 2 + 1] = outR * g;
        minGain = std::min(minGain, g);
    }
    m_lastReductionDb = minGain < 1.0f ? 20.0f * std::log10(std::max(minGain, 1e-6f)) : 0.0f;
}

}
