// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "Delay.h"

#include <algorithm>
#include <cmath>

void Delay::prepare(int sampleRate, float maxMs)
{
    m_sampleRate = sampleRate;
    m_size = std::max(1, static_cast<int>(std::lround(maxMs / 1000.0f * sampleRate)));
    m_bufL.assign(static_cast<size_t>(m_size), 0.0f);
    m_bufR.assign(static_cast<size_t>(m_size), 0.0f);
    m_write = 0;
    // Constante de unos 50 ms para deslizar el tiempo de retardo.
    m_glide = 1.0f - std::exp(-1.0f / (0.05f * static_cast<float>(sampleRate)));
}

void Delay::reset()
{
    std::fill(m_bufL.begin(), m_bufL.end(), 0.0f);
    std::fill(m_bufR.begin(), m_bufR.end(), 0.0f);
    m_write = 0;
    m_delayCurrent = m_delayTarget;
    m_mixApplied = m_mix;
}

void Delay::setParams(float timeMs, float feedback, float mix)
{
    const float samples = timeMs / 1000.0f * static_cast<float>(m_sampleRate);
    m_delayTarget = std::clamp(samples, 1.0f, static_cast<float>(m_size - 2));
    if (!m_delayPrimed) {
        m_delayCurrent = m_delayTarget;
        m_delayPrimed = true;
    }
    m_feedback = std::clamp(feedback, 0.0f, 0.95f);
    m_mix = std::clamp(mix, 0.0f, 1.0f);
}

void Delay::process(float* interleavedStereo, int frames)
{
    if (m_size <= 2 || frames <= 0) return;

    const float mixStep = (m_mix - m_mixApplied) / static_cast<float>(frames);
    float mix = m_mixApplied;
    for (int n = 0; n < frames; ++n) {
        m_delayCurrent += (m_delayTarget - m_delayCurrent) * m_glide;
        mix += mixStep;

        float readPos = static_cast<float>(m_write) - m_delayCurrent;
        if (readPos < 0.0f) readPos += static_cast<float>(m_size);
        const int i0 = static_cast<int>(readPos);
        const int i1 = (i0 + 1) % m_size;
        const float frac = readPos - static_cast<float>(i0);
        const float dL = m_bufL[static_cast<size_t>(i0)] +
                         (m_bufL[static_cast<size_t>(i1)] - m_bufL[static_cast<size_t>(i0)]) * frac;
        const float dR = m_bufR[static_cast<size_t>(i0)] +
                         (m_bufR[static_cast<size_t>(i1)] - m_bufR[static_cast<size_t>(i0)]) * frac;

        const float inL = interleavedStereo[n * 2];
        const float inR = interleavedStereo[n * 2 + 1];

        m_bufL[static_cast<size_t>(m_write)] = inL + dL * m_feedback;
        m_bufR[static_cast<size_t>(m_write)] = inR + dR * m_feedback;

        interleavedStereo[n * 2] = inL + dL * mix;
        interleavedStereo[n * 2 + 1] = inR + dR * mix;

        if (++m_write >= m_size) m_write = 0;
    }
    m_mixApplied = m_mix;
}
