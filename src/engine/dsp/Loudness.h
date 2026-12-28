// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Sonoridad según ITU-R BS.1770-4 / EBU R128: filtro K (estante + paso alto)
// y media cuadrática por canal. Dos usos:
//  * ShortTermLoudness: sonoridad a corto plazo (ventana de 3 s) del master,
//    calculada en el hilo de audio sin reservar memoria.
//  * integratedLoudness(): sonoridad integrada de una pista entera con las
//    compuertas absoluta (−70 LUFS) y relativa (−10 LU), para normalizar.
// Implementación propia para no añadir dependencias (libebur128 hace lo mismo).

#include <array>
#include <cstdint>
#include <vector>

namespace dsp {

inline constexpr double k_LoudnessFloorLufs = -70.0;

// Biquad en forma directa II transpuesta, en doble precisión (el paso alto del
// filtro K está a 38 Hz y en float acumula error).
struct Biquad
{
    double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 }, a1 { 0.0 }, a2 { 0.0 };
    double z1 { 0.0 }, z2 { 0.0 };

    double process(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0.0; }
};

// Filtro K de BS.1770 para una frecuencia de muestreo cualquiera.
class KWeighting
{
public:
    explicit KWeighting(double sampleRate = 48000.0) { setSampleRate(sampleRate); }
    void setSampleRate(double sampleRate);
    double process(double x) { return m_highPass.process(m_shelf.process(x)); }
    void clear()
    {
        m_shelf.clear();
        m_highPass.clear();
    }

private:
    Biquad m_shelf;
    Biquad m_highPass;
};

// Sonoridad a corto plazo de una señal estéreo intercalada: media de los
// últimos 30 bloques de 100 ms. Sin reservas de memoria en process().
class ShortTermLoudness
{
public:
    explicit ShortTermLoudness(double sampleRate = 48000.0) { setSampleRate(sampleRate); }
    void setSampleRate(double sampleRate);
    void process(const float* interleaved, int frames);
    void reset();
    // LUFS de los últimos 3 s (k_LoudnessFloorLufs si es silencio o aún no hay datos).
    [[nodiscard]] double lufs() const { return m_lufs; }

private:
    static constexpr int k_Blocks = 30; // 30 × 100 ms = 3 s
    KWeighting m_k[2];
    std::array<double, k_Blocks> m_blockPower {};
    int m_blockIndex { 0 };
    int m_blocksFilled { 0 };
    int m_blockFrames { 4800 };
    int m_framesInBlock { 0 };
    double m_accum { 0.0 };
    double m_lufs { k_LoudnessFloorLufs };
};

// Sonoridad integrada de audio estéreo intercalado. Devuelve
// k_LoudnessFloorLufs si todo queda por debajo de la compuerta absoluta.
[[nodiscard]] double integratedLoudness(const float* interleaved, std::int64_t frames,
                                        double sampleRate);

} // namespace dsp
