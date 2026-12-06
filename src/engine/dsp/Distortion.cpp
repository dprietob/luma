// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "Distortion.h"

#include <algorithm>
#include <cmath>

void Distortion::setParams(float drive, float mix)
{
    m_drive = std::max(1.0f, drive);
    m_mix = std::clamp(mix, 0.0f, 1.0f);
}

void Distortion::process(float* interleavedStereo, int frames)
{
    if (frames <= 0 || (m_mix <= 0.0f && m_mixApplied <= 0.0f)) return;

    const float norm = 1.0f / std::tanh(m_drive);
    const float mixStep = (m_mix - m_mixApplied) / static_cast<float>(frames);
    float mix = m_mixApplied;
    for (int n = 0; n < frames; ++n) {
        mix += mixStep;
        for (int c = 0; c < 2; ++c) {
            const float in = interleavedStereo[n * 2 + c];
            const float wet = std::tanh(m_drive * in) * norm;
            interleavedStereo[n * 2 + c] = in * (1.0f - mix) + wet * mix;
        }
    }
    m_mixApplied = m_mix;
}
