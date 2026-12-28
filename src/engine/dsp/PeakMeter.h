// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Medidor de pico en dBFS para la interfaz: recibe el pico de cada tick del
// motor (unas 30 veces por segundo), mantiene el máximo reciente durante un
// tiempo y luego lo deja caer, y recuerda si se ha llegado a 0 dBFS (clip)
// hasta que alguien lo borra. Vive en el hilo principal.

#include "dsp/Decibels.h"

namespace dsp {

class PeakMeter
{
public:
    static constexpr int k_HoldTicks = 45;           // ~1,5 s a 30 Hz
    static constexpr float k_DecayDbPerTick = 0.66f; // ~20 dB/s
    static constexpr float k_ClipThreshold = 0.999f; // 0 dBFS (−0,01 dB)

    // Devuelve true si algún valor visible ha cambiado.
    bool update(float left, float right)
    {
        const float peak = std::max(left, right);
        const float db = gainToDb(peak);
        const float oldDb = m_peakDb;
        const float oldHold = m_holdDb;
        const bool oldClip = m_clipped;

        m_peakDb = db;
        if (db >= m_holdDb) {
            m_holdDb = db;
            m_holdTicks = k_HoldTicks;
        } else if (m_holdTicks > 0) {
            --m_holdTicks;
        } else {
            m_holdDb = std::max(db, m_holdDb - k_DecayDbPerTick);
        }
        if (peak >= k_ClipThreshold) m_clipped = true;
        return oldDb != m_peakDb || oldHold != m_holdDb || oldClip != m_clipped;
    }

    // Vuelve al silencio (canal parado); el clip se mantiene hasta resetClip().
    bool reset()
    {
        const bool changed = m_peakDb != k_SilenceDb || m_holdDb != k_SilenceDb;
        m_peakDb = m_holdDb = k_SilenceDb;
        m_holdTicks = 0;
        return changed;
    }

    bool resetClip()
    {
        const bool changed = m_clipped;
        m_clipped = false;
        return changed;
    }

    [[nodiscard]] float peakDb() const { return m_peakDb; }
    [[nodiscard]] float holdDb() const { return m_holdDb; }
    [[nodiscard]] bool clipped() const { return m_clipped; }

private:
    float m_peakDb { k_SilenceDb };
    float m_holdDb { k_SilenceDb };
    int m_holdTicks { 0 };
    bool m_clipped { false };
};

} // namespace dsp
