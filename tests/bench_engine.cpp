// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Banco de pruebas del motor de audio.
//
// Renderiza N voces con la cadena de efectos completa llamando directamente a
// PortAudioBackend::renderRoute(), sin dispositivo de audio, y mide el tiempo
// de cada bloque frente a su presupuesto (frames / sample rate). Sirve para
// comparar el coste del motor antes y después de cada cambio de la fase 1.
//
// Uso:
//   bench_engine [--voices 40] [--seconds 30] [--frames 256]
//                [--stretch 0.25] [--no-fx] [--fail-late]
//
// --stretch  fracción de voces con cambio de tono/velocidad (SoundTouch)
// --fail-late  sale con código 1 si algún bloque supera el presupuesto en
//              tiempo de CPU del hilo (el de reloj depende de la máquina)

#include "backend/PortAudioBackend.h"

#include "TestAudio.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTemporaryDir>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <numeric>
#include <vector>

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Luma audio engine benchmark"));
    parser.addHelpOption();
    const QCommandLineOption voicesOpt(QStringLiteral("voices"), QStringLiteral("Voices"),
                                       QStringLiteral("n"), QStringLiteral("40"));
    const QCommandLineOption secondsOpt(QStringLiteral("seconds"),
                                        QStringLiteral("Seconds of audio to render"),
                                        QStringLiteral("s"), QStringLiteral("30"));
    const QCommandLineOption framesOpt(QStringLiteral("frames"), QStringLiteral("Block size"),
                                       QStringLiteral("n"), QStringLiteral("256"));
    const QCommandLineOption stretchOpt(QStringLiteral("stretch"),
                                        QStringLiteral("Fraction of voices with pitch/tempo"),
                                        QStringLiteral("f"), QStringLiteral("0.25"));
    const QCommandLineOption noFxOpt(QStringLiteral("no-fx"), QStringLiteral("Disable effects"));
    const QCommandLineOption failLateOpt(QStringLiteral("fail-late"),
                                         QStringLiteral("Exit 1 if any block is late"));
    parser.addOptions({ voicesOpt, secondsOpt, framesOpt, stretchOpt, noFxOpt, failLateOpt });
    parser.process(app);

    const int voices = std::max(1, parser.value(voicesOpt).toInt());
    const double seconds = std::max(0.1, parser.value(secondsOpt).toDouble());
    const auto frames =
        static_cast<unsigned long>(std::clamp(parser.value(framesOpt).toInt(), 16, 8192));
    const double stretch = std::clamp(parser.value(stretchOpt).toDouble(), 0.0, 1.0);
    const bool fx = !parser.isSet(noFxOpt);
    constexpr double k_OutputRate = 48000.0;

    QTemporaryDir dir;
    // Fuente a 44,1 kHz para que el motor tenga que remuestrear, como en la
    // mayoría de proyectos reales con MP3.
    const QString wav = dir.filePath(QStringLiteral("bench.wav"));
    if (!testaudio::writeToneWav(wav, 20.0, 44100)) {
        std::fprintf(stderr, "could not write %s\n", qPrintable(wav));
        return 2;
    }

    PortAudioBackend backend;
    backend.setChannelMasterVolume(0.8f);
    const QList<float> eqGains { 3, 2, 0, -2, 0, 1, 2, 0, -1, 2 };
    const int stretched = static_cast<int>(voices * stretch);
    for (int i = 0; i < voices; ++i) {
        const int id = backend.loadSource(wav);
        if (id < 0) {
            std::fprintf(stderr, "loadSource failed\n");
            return 2;
        }
        backend.setVoiceVolume(id, 0.1f);
        backend.setVoicePan(id, (i % 5 - 2) * 0.4f);
        backend.setVoiceLooping(id, true);
        if (fx) {
            backend.setVoiceEq(id, true, eqGains);
            backend.setVoiceDistortion(id, true, 4.0f, 0.3f);
            backend.setVoiceDelay(id, true, 250.0f, 0.4f, 0.3f);
            backend.setVoiceReverb(id, true, 0.6f, 0.4f, 0.25f);
        }
        if (i < stretched) {
            backend.setVoicePitch(id, true, 2.0f);
            backend.setVoiceSpeed(id, true, 1.1f);
        }
        backend.playVoice(id, true);
    }

    const auto blocks = static_cast<size_t>(seconds * k_OutputRate / static_cast<double>(frames));
    const double budgetMs = 1000.0 * static_cast<double>(frames) / k_OutputRate;
    std::vector<float> out(frames * 2);
    std::vector<double> ms;
    ms.reserve(blocks);
    // Tiempo de CPU del hilo por bloque: excluye las pausas del sistema (otro
    // proceso, la máquina virtual), así distingue el coste real del motor del
    // ruido del entorno donde se mide.
    std::vector<double> cpuMs;
    cpuMs.reserve(blocks);
    const auto threadCpuMs = []() {
        timespec ts {};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
        return static_cast<double>(ts.tv_sec) * 1e3 + static_cast<double>(ts.tv_nsec) / 1e6;
    };

    // Calentamiento: rellena buffers internos de SoundTouch y de los efectos.
    for (int i = 0; i < 50; ++i) backend.renderRoute(out.data(), frames, false);

    for (size_t b = 0; b < blocks; ++b) {
        const double c0 = threadCpuMs();
        const auto t0 = std::chrono::steady_clock::now();
        backend.renderRoute(out.data(), frames, false);
        const auto t1 = std::chrono::steady_clock::now();
        cpuMs.push_back(threadCpuMs() - c0);
        ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    std::vector<double> sorted = ms;
    std::sort(sorted.begin(), sorted.end());
    const double mean = std::accumulate(ms.begin(), ms.end(), 0.0) / static_cast<double>(ms.size());
    const double p99 = sorted.at(std::min(sorted.size() - 1, sorted.size() * 99 / 100));
    const double worst = sorted.back();
    const auto late = static_cast<size_t>(
        std::count_if(ms.begin(), ms.end(), [&](double v) { return v > budgetMs; }));
    const auto half = static_cast<size_t>(
        std::count_if(ms.begin(), ms.end(), [&](double v) { return v > budgetMs / 2; }));

    const double cpuWorst = *std::max_element(cpuMs.begin(), cpuMs.end());
    const auto cpuLate = static_cast<size_t>(
        std::count_if(cpuMs.begin(), cpuMs.end(), [&](double v) { return v > budgetMs; }));

    std::printf("Luma engine benchmark\n");
    std::printf("  voices %d (%d with pitch/tempo), effects %s, block %lu frames @ %.0f Hz\n",
                voices, stretched, fx ? "on" : "off", frames, k_OutputRate);
    std::printf("  blocks %zu, budget %.3f ms\n", ms.size(), budgetMs);
    std::printf("  mean %.3f ms (%.1f%% of budget)\n", mean, 100.0 * mean / budgetMs);
    std::printf("  p99  %.3f ms (%.1f%%)\n", p99, 100.0 * p99 / budgetMs);
    std::printf("  max  %.3f ms (%.1f%%)\n", worst, 100.0 * worst / budgetMs);
    std::printf("  blocks over 50%% of budget: %zu, over budget (late): %zu\n", half, late);
    std::printf("  thread CPU time: max %.3f ms (%.1f%%), blocks over budget: %zu\n", cpuWorst,
                100.0 * cpuWorst / budgetMs, cpuLate);
    std::printf("RESULT voices=%d mean_ms=%.4f p99_ms=%.4f max_ms=%.4f late=%zu cpu_max_ms=%.4f "
                "cpu_late=%zu blocks=%zu\n",
                voices, mean, p99, worst, late, cpuWorst, cpuLate, ms.size());

    // --fail-late mira el tiempo de CPU: el de reloj depende de la máquina.
    return (parser.isSet(failLateOpt) && cpuLate > 0) ? 1 : 0;
}
