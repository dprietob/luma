// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Prueba de resistencia (fase 10).
//
// Monta Luma entero sin interfaz ni tarjeta de sonido: motor real
// (PortAudioBackend, con un hilo que renderiza al ritmo de una tarjeta de
// 48 kHz y bloques de 256), presets, cues, comandos y la mesa de control con un
// transporte en memoria que la maneja como lo haría alguien en una función:
// faders, mute, PLAY/STOP, SET, cambios de preset y GO. Durante el tiempo
// pedido mide los bloques que se pasan de su presupuesto y la memoria (RSS).
//
// Uso:
//   soak_engine [--minutes 240] [--audio-minutes 120] [--presets 4]
//               [--channels 12] [--preset-every 180] [--report-every 60]
//               [--cache-mb 512] [--dir DIR]
//
// Sale con 1 si hubo bloques tardíos en tiempo de CPU o si el pico de memoria
// del último cuarto supera al del segundo en más de --leak-mb.

#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "UndoManager.h"
#include "backend/PortAudioBackend.h"
#include "control/ControlCommands.h"
#include "control/ControlSurfaceManager.h"
#include "control/SurfaceProtocol.h"
#include "control/SurfaceTransport.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"

#include "TestAudio.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>
#include <vector>

namespace {

// Transporte en memoria: lo que «envía» Luma se descarta (se cuenta) y las
// líneas de la mesa se inyectan desde el bucle de la prueba.
class LoopbackSurface final : public SurfaceTransport
{
public:
    using SurfaceTransport::SurfaceTransport;
    void setPort(const QString&) override {}
    void start() override
    {
        open = true;
        emit openChanged(true, QStringLiteral("loopback"));
    }
    void stop() override {}
    void send(const QByteArray& data) override { bytesSent += data.size(); }
    bool isOpen() const override { return open; }
    QString openPort() const override { return QStringLiteral("loopback"); }
    void receive(const QByteArray& line) { emit lineReceived(line); }

    bool open { false };
    qint64 bytesSent { 0 };
};

qint64 rssKb()
{
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray& line : f.readAll().split('\n'))
        if (line.startsWith("VmRSS:")) return line.mid(6).trimmed().split(' ').first().toLongLong();
    return -1;
}

double threadCpuMs()
{
    timespec ts {};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<double>(ts.tv_sec) * 1e3 + static_cast<double>(ts.tv_nsec) / 1e6;
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Luma soak test"));
    parser.addHelpOption();
    const auto opt = [&](const char* name, const char* help, const char* def) {
        QCommandLineOption o(QLatin1String(name), QLatin1String(help), QStringLiteral("n"),
                             QLatin1String(def));
        parser.addOption(o);
        return o;
    };
    const auto minutesOpt = opt("minutes", "Test length in minutes", "240");
    const auto audioOpt = opt("audio-minutes", "Total audio in the project, minutes", "120");
    const auto presetsOpt = opt("presets", "Presets", "4");
    const auto channelsOpt = opt("channels", "Channels", "12");
    const auto presetEveryOpt = opt("preset-every", "Seconds between preset changes", "180");
    const auto reportOpt = opt("report-every", "Seconds between reports", "60");
    const auto cacheOpt = opt("cache-mb", "Decoded audio cache, MB", "512");
    const auto leakOpt = opt("leak-mb", "Allowed growth of the memory peak, MB", "48");
    const QCommandLineOption dirOpt(QStringLiteral("dir"),
                                    QStringLiteral("Folder for the generated tracks (kept)"),
                                    QStringLiteral("path"));
    parser.addOption(dirOpt);
    parser.process(app);

    const double minutes = std::max(0.2, parser.value(minutesOpt).toDouble());
    const double audioMinutes = std::max(1.0, parser.value(audioOpt).toDouble());
    const int presets = std::clamp(parser.value(presetsOpt).toInt(), 1, 64);
    const int channels = std::clamp(parser.value(channelsOpt).toInt(), 1, 64);
    const int presetEvery = std::max(5, parser.value(presetEveryOpt).toInt());
    const int reportEvery = std::max(5, parser.value(reportOpt).toInt());
    const qint64 leakKb = parser.value(leakOpt).toLongLong() * 1024;

    // --- Pistas: el audio total repartido entre todos los canales de todos los presets ---
    QTemporaryDir tmp;
    const QString dir = parser.isSet(dirOpt) ? parser.value(dirOpt) : tmp.path();
    QDir().mkpath(dir);
    const int tracks = presets * channels;
    const double trackSeconds = audioMinutes * 60.0 / tracks;
    std::printf("Luma soak test: %.1f min, %d presets x %d channels, %d tracks of %.0f s "
                "(%.0f min of audio)\n",
                minutes, presets, channels, tracks, trackSeconds, audioMinutes);
    QStringList paths;
    for (int t = 0; t < tracks; ++t) {
        const QString path =
            QDir(dir).filePath(QStringLiteral("track%1.wav").arg(t, 3, 10, QLatin1Char('0')));
        // Se reutilizan si ya existen con la duración pedida (--dir).
        const qint64 expected = static_cast<qint64>(trackSeconds * 44100) * 4 + 44;
        if (!QFileInfo::exists(path) || std::abs(QFileInfo(path).size() - expected) > 4096) {
            if (!testaudio::writeToneWav(path, trackSeconds, 44100, 2, 220.0 + 20.0 * (t % 12),
                                         0.3f)) {
                std::fprintf(stderr, "could not write %s\n", qPrintable(path));
                return 2;
            }
        }
        paths << path;
    }
    std::printf("  tracks ready in %s\n", qPrintable(dir));

    // --- Luma sin interfaz ---
    PortAudioBackend backend;
    backend.setDecodeCacheBytes(parser.value(cacheOpt).toLongLong() * 1024 * 1024);
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    engine.setChannelCount(channels);
    PresetManager presetManager(&engine, &master);
    FlowManager flows(&engine, &presetManager, &backend);
    CueList cues(&engine, &presetManager, &flows);
    UndoManager undo;
    ControlCommands cmd(&engine, &presetManager, &cues, &flows, &undo);
    LoopbackSurface transport;
    ControlSurfaceManager surface(&transport, &cmd, &engine, &presetManager, &cues);

    const qint64 rssStart = rssKb();
    for (int p = 0; p < presets; ++p) {
        cmd.selectPreset(p);
        for (int c = 0; c < channels; ++c) {
            cmd.bindTrack(c, paths.at(p * channels + c));
            cmd.setLoop(c, c % 3 == 0);
        }
        // Un cue por preset: lo lanza y arranca la mitad de sus canales.
        cmd.addCue({ { QStringLiteral("name"), QStringLiteral("Preset %1").arg(p + 1) },
                     { QStringLiteral("action"), int(CueList::ActionPreset) },
                     { QStringLiteral("preset"), p } });
    }
    cmd.selectPreset(0);

    // Hilo de audio al ritmo de una tarjeta: 256 frames a 48 kHz.
    constexpr unsigned long k_Frames = 256;
    constexpr double k_BudgetMs = 1000.0 * k_Frames / 48000.0;
    std::atomic<bool> running { true };
    std::atomic<quint64> blocks { 0 };
    std::atomic<quint64> lateCpu { 0 };
    std::atomic<quint64> lateWall { 0 };
    std::atomic<double> worstCpu { 0.0 };
    std::thread audio([&]() {
        std::vector<float> out(k_Frames * 2);
        auto next = std::chrono::steady_clock::now();
        const auto period = std::chrono::microseconds(static_cast<long>(k_BudgetMs * 1000.0));
        while (running.load()) {
            const double c0 = threadCpuMs();
            const auto t0 = std::chrono::steady_clock::now();
            backend.renderRoute(out.data(), k_Frames, false);
            const double cpu = threadCpuMs() - c0;
            const double wall =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                    .count();
            blocks.fetch_add(1);
            if (cpu > k_BudgetMs) lateCpu.fetch_add(1);
            if (wall > k_BudgetMs) lateWall.fetch_add(1);
            if (cpu > worstCpu.load()) worstCpu.store(cpu);
            next += period;
            std::this_thread::sleep_until(next);
            if (std::chrono::steady_clock::now() > next + period * 4)
                next = std::chrono::steady_clock::now(); // la máquina se detuvo: no recuperar a
                                                         // ráfagas
        }
    });

    // El temporizador del VU (fundidos, fin de pista, liberación diferida).
    QTimer vu;
    vu.setInterval(33);
    QObject::connect(&vu, &QTimer::timeout, &backend,
                     [&]() { QMetaObject::invokeMethod(&backend, "onVuTimerTick"); });
    vu.start();

    // --- La mesa, manejada como en una función ---
    transport.start();
    transport.receive(surface::hello(surface::k_ProtocolVersion, 8));
    QRandomGenerator rng(20261228);
    QTimer hands;
    hands.setInterval(120);
    int faderPos[8] = { 0 };
    QObject::connect(&hands, &QTimer::timeout, [&]() {
        transport.receive("HB");
        const int strip = rng.bounded(8);
        const int what = rng.bounded(100);
        if (what < 60) {
            // Fader que sube o baja poco a poco (recoge y actúa).
            faderPos[strip] = std::clamp(faderPos[strip] + rng.bounded(-300, 301), 0, 4095);
            transport.receive(surface::analog(strip, faderPos[strip]));
        } else if (what < 75) {
            transport.receive(surface::analog(16 + strip, rng.bounded(4096)));
        } else if (what < 85) {
            const int id = 32 + strip * 5 + 3; // PLAY
            transport.receive(surface::button(id, true));
            transport.receive(surface::button(id, false));
        } else if (what < 90) {
            const int id = 32 + strip * 5 + rng.bounded(3); // M, S o PFL
            transport.receive(surface::button(id, true));
            transport.receive(surface::button(id, false));
        } else if (what < 93) {
            const int id = 32 + strip * 5 + 4; // STOP
            transport.receive(surface::button(id, true));
            transport.receive(surface::button(id, false));
        } else if (what < 95) {
            const int id = rng.bounded(2) ? 73 : 72; // SET
            transport.receive(surface::button(id, true));
            transport.receive(surface::button(id, false));
        }
    });
    hands.start();

    // GO cada cierto tiempo (cambia de preset por el cue), y vuelta al
    // principio de la lista al llegar al final.
    QTimer goTimer;
    goTimer.setInterval(presetEvery * 1000);
    int presetChanges = 0;
    QObject::connect(&goTimer, &QTimer::timeout, [&]() {
        if (cues.standby() >= cues.count()) cmd.setCueStandby(0);
        cmd.go();
        ++presetChanges;
    });
    goTimer.start();

    // --- Informe ---
    QElapsedTimer clock;
    clock.start();
    std::vector<std::pair<double, qint64>> samples; // minuto, RSS
    qint64 peak = 0;
    const auto report = [&]() {
        const qint64 rss = rssKb();
        peak = std::max(peak, rss);
        const double min = clock.elapsed() / 60000.0;
        samples.emplace_back(min, rss);
        std::printf("  %6.1f min  RSS %7.1f MB  cache %6.1f MB  blocks %llu  late(cpu) %llu  "
                    "late(wall) %llu  worst %.2f ms  preset %d  surface %lld B\n",
                    min, rss / 1024.0, backend.decodeService()->cacheBytes() / 1048576.0,
                    static_cast<unsigned long long>(blocks.load()),
                    static_cast<unsigned long long>(lateCpu.load()),
                    static_cast<unsigned long long>(lateWall.load()), worstCpu.load(),
                    presetManager.activePreset() + 1, static_cast<long long>(transport.bytesSent));
        std::fflush(stdout);
    };
    QTimer reporter;
    reporter.setInterval(reportEvery * 1000);
    QObject::connect(&reporter, &QTimer::timeout, report);
    reporter.start();
    QTimer::singleShot(static_cast<int>(minutes * 60000), &app, &QCoreApplication::quit);
    std::printf("  RSS at start %.1f MB, budget %.2f ms per block\n", rssStart / 1024.0,
                k_BudgetMs);
    app.exec();

    running.store(false);
    audio.join();
    report();

    // Fuga: se compara el pico de memoria del último cuarto con el del
    // segundo cuarto (el primero incluye el calentamiento: caché y presets
    // cargándose por primera vez). Con presets que cambian cada pocos minutos
    // la memoria sube y baja; lo que importa es que los picos no crezcan.
    const auto peakBetween = [&](double from, double to) {
        qint64 p = 0;
        for (const auto& s : samples)
            if (s.first >= from && s.first <= to) p = std::max(p, s.second);
        return p;
    };
    const qint64 early = peakBetween(minutes * 0.25, minutes * 0.5);
    const qint64 late = peakBetween(minutes * 0.75, minutes * 1.01);
    const qint64 growth = early > 0 && late > 0 ? late - early : 0;
    std::printf("Result: %llu blocks, %llu late in CPU time, %llu late in wall time, worst "
                "%.2f ms of %.2f; %d preset changes; RSS peak %.1f MB, peak in the 2nd quarter "
                "%.1f MB, in the last quarter %.1f MB (%+.1f MB)\n",
                static_cast<unsigned long long>(blocks.load()),
                static_cast<unsigned long long>(lateCpu.load()),
                static_cast<unsigned long long>(lateWall.load()), worstCpu.load(), k_BudgetMs,
                presetChanges, peak / 1024.0, early / 1024.0, late / 1024.0, growth / 1024.0);
    const bool ok = lateCpu.load() == 0 && growth <= leakKb;
    std::printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
