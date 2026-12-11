// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include "EffectTypes.h"
#include "Eq.h"
#include "Reverb.h"

#include <soundtouch/SoundTouch.h>

#include <array>
#include <atomic>
#include <cstdint>

class VoiceEffects
{
public:
    explicit VoiceEffects(int sampleRate);

    void setReverb(bool enabled, float roomSize, float damping, float mix);
    void setPitch(bool enabled, float semitones);
    void setSpeed(bool enabled, float tempo);
    void setEq(bool enabled, const float* gainsDb, int count);
    // Orden de la cadena: permutación de fx::Stage (EQ y reverb).
    void setChainOrder(const int* order, int count);

    // --- Hilo de audio ---
    [[nodiscard]] bool timeStretchActive() const;
    [[nodiscard]] soundtouch::SoundTouch& stretcher() { return m_st; }
    void syncStretchParams();
    void processChain(float* interleavedStereo, int frames);

private:
    int m_sampleRate;

    soundtouch::SoundTouch m_st;
    Reverb m_reverb;
    Eq m_eq;

    std::atomic<bool> m_reverbEnabled { false };
    std::atomic<float> m_reverbRoom { 0.5f };
    std::atomic<float> m_reverbDamp { 0.5f };
    std::atomic<float> m_reverbMix { 0.3f };

    std::atomic<bool> m_pitchEnabled { false };
    std::atomic<float> m_pitchSemitones { 0.0f };

    std::atomic<bool> m_speedEnabled { false };
    std::atomic<float> m_speedTempo { 1.0f };

    // Estado anterior de cada efecto, visto desde el hilo de audio: al pasar de
    // apagado a encendido se vacían sus buffers para no soltar una cola vieja.
    bool m_reverbWasOn { false };
    bool m_eqWasOn { false };

    std::atomic<bool> m_eqEnabled { false };
    std::array<std::atomic<float>, fx::k_EqBandCount> m_eqGains {};
    // Una etapa cada 4 bits, la primera en los bits bajos.
    std::atomic<std::uint32_t> m_chainOrder { fx::k_DefaultChainOrder };

    void processStage(int stage, float* interleavedStereo, int frames);
};
