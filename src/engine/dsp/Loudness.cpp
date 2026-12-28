// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "dsp/Loudness.h"

#include <cmath>

namespace dsp {

namespace {

constexpr double k_Pi = 3.14159265358979323846;

// Potencia media (suma de canales con peso 1) → LUFS.
double powerToLufs(double power)
{
    if (!(power > 0.0)) return k_LoudnessFloorLufs;
    return std::max(k_LoudnessFloorLufs, -0.691 + 10.0 * std::log10(power));
}

} // namespace

void KWeighting::setSampleRate(double fs)
{
    // Coeficientes de BS.1770 recalculados para fs (los publicados son de
    // 48 kHz); fórmulas de la especificación de libebur128.
    {
        const double f0 = 1681.974450955533;
        const double G = 3.999843853973347;
        const double Q = 0.7071752369554196;
        const double K = std::tan(k_Pi * f0 / fs);
        const double Vh = std::pow(10.0, G / 20.0);
        const double Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        m_shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        m_shelf.b1 = 2.0 * (K * K - Vh) / a0;
        m_shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        m_shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        m_shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444;
        const double Q = 0.5003270373238773;
        const double K = std::tan(k_Pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        m_highPass.b0 = 1.0;
        m_highPass.b1 = -2.0;
        m_highPass.b2 = 1.0;
        m_highPass.a1 = 2.0 * (K * K - 1.0) / a0;
        m_highPass.a2 = (1.0 - K / Q + K * K) / a0;
    }
    clear();
}

void ShortTermLoudness::setSampleRate(double sampleRate)
{
    m_k[0].setSampleRate(sampleRate);
    m_k[1].setSampleRate(sampleRate);
    m_blockFrames = std::max(1, static_cast<int>(std::lround(sampleRate * 0.1)));
    reset();
}

void ShortTermLoudness::reset()
{
    m_k[0].clear();
    m_k[1].clear();
    m_blockPower.fill(0.0);
    m_blockIndex = 0;
    m_blocksFilled = 0;
    m_framesInBlock = 0;
    m_accum = 0.0;
    m_lufs = k_LoudnessFloorLufs;
}

void ShortTermLoudness::process(const float* in, int frames)
{
    for (int i = 0; i < frames; ++i) {
        const double l = m_k[0].process(in[i * 2]);
        const double r = m_k[1].process(in[i * 2 + 1]);
        m_accum += l * l + r * r;
        if (++m_framesInBlock < m_blockFrames) continue;

        m_blockPower[static_cast<size_t>(m_blockIndex)] = m_accum / m_blockFrames;
        m_blockIndex = (m_blockIndex + 1) % k_Blocks;
        m_blocksFilled = std::min(k_Blocks, m_blocksFilled + 1);
        m_framesInBlock = 0;
        m_accum = 0.0;

        double sum = 0.0;
        for (int b = 0; b < m_blocksFilled; ++b) sum += m_blockPower[static_cast<size_t>(b)];
        // Hasta tener 3 s se promedia lo que hay (la lectura no salta al empezar).
        m_lufs = powerToLufs(sum / m_blocksFilled);
    }
}

double integratedLoudness(const float* in, std::int64_t frames, double sampleRate)
{
    if (!in || frames <= 0 || sampleRate <= 0.0) return k_LoudnessFloorLufs;

    // Potencia por bloque de 100 ms; los bloques de 400 ms con solape del 75 %
    // se forman sumando cuatro consecutivos.
    const std::int64_t step = std::max<std::int64_t>(1, std::llround(sampleRate * 0.1));
    KWeighting k[2] { KWeighting(sampleRate), KWeighting(sampleRate) };
    std::vector<double> sub;
    sub.reserve(static_cast<size_t>(frames / step + 1));
    double accum = 0.0;
    std::int64_t inStep = 0;
    for (std::int64_t i = 0; i < frames; ++i) {
        const double l = k[0].process(in[i * 2]);
        const double r = k[1].process(in[i * 2 + 1]);
        accum += l * l + r * r;
        if (++inStep == step) {
            sub.push_back(accum);
            accum = 0.0;
            inStep = 0;
        }
    }
    if (sub.size() < 4) {
        // Pista de menos de 400 ms: un único bloque con lo que haya.
        double total = accum;
        for (double s : sub) total += s;
        const double power = total / static_cast<double>(frames);
        const double lufs = powerToLufs(power);
        return lufs <= k_LoudnessFloorLufs ? k_LoudnessFloorLufs : lufs;
    }

    std::vector<double> blocks;
    blocks.reserve(sub.size() - 3);
    for (size_t i = 0; i + 3 < sub.size(); ++i)
        blocks.push_back((sub[i] + sub[i + 1] + sub[i + 2] + sub[i + 3]) /
                         static_cast<double>(step * 4));

    // Compuerta absoluta: −70 LUFS.
    const double absGatePower = std::pow(10.0, (-70.0 + 0.691) / 10.0);
    double sum = 0.0;
    size_t count = 0;
    for (double p : blocks)
        if (p > absGatePower) {
            sum += p;
            ++count;
        }
    if (count == 0) return k_LoudnessFloorLufs;

    // Compuerta relativa: 10 LU por debajo de la media de los que pasan la absoluta.
    const double relGatePower = (sum / static_cast<double>(count)) * std::pow(10.0, -1.0);
    sum = 0.0;
    count = 0;
    for (double p : blocks)
        if (p > absGatePower && p > relGatePower) {
            sum += p;
            ++count;
        }
    if (count == 0) return k_LoudnessFloorLufs;
    return powerToLufs(sum / static_cast<double>(count));
}

} // namespace dsp
