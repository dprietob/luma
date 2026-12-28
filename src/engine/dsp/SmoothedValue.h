// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Valor que llega a su objetivo con una rampa lineal muestra a muestra, para
// que los cambios de volumen, panorama o master no produzcan clics. Solo lo usa
// el hilo de audio.

namespace dsp {

class SmoothedValue
{
public:
    explicit SmoothedValue(float initial = 0.0f)
        : m_current(initial)
        , m_target(initial)
    {}

    // Fija el valor sin rampa (al empezar a reproducir, por ejemplo).
    void reset(float value)
    {
        m_current = m_target = value;
        m_step = 0.0f;
        m_remaining = 0;
    }

    // Lleva el valor a `target` en `steps` muestras. Si el objetivo no cambia
    // no reinicia la rampa en curso.
    void setTarget(float target, int steps)
    {
        if (target == m_target && m_remaining > 0) return;
        m_target = target;
        if (steps <= 0) {
            m_current = target;
            m_remaining = 0;
            m_step = 0.0f;
            return;
        }
        m_remaining = steps;
        m_step = (m_target - m_current) / static_cast<float>(steps);
    }

    float next()
    {
        if (m_remaining > 0) {
            m_current += m_step;
            if (--m_remaining == 0) m_current = m_target;
        }
        return m_current;
    }

    [[nodiscard]] float current() const { return m_current; }
    [[nodiscard]] float target() const { return m_target; }
    [[nodiscard]] bool isSmoothing() const { return m_remaining > 0; }

private:
    float m_current;
    float m_target;
    float m_step { 0.0f };
    int m_remaining { 0 };
};

}
