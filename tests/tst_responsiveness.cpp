// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Mide cuánto se bloquea el hilo principal (el de la interfaz) en las
// operaciones de carga. Un temporizador late cada 5 ms mientras se ejecuta la
// operación dentro del bucle de eventos; el mayor hueco entre latidos es el
// tiempo que la ventana habría estado congelada. Funciona igual si la
// operación es síncrona (hoy) o asíncrona (tras la fase 2).
//
// El objetivo de la fase 2 es no superar k_TargetStallMs. Hasta entonces las
// comprobaciones están marcadas como fallo esperado (QEXPECT_FAIL): cuando la
// fase 2 lo cumpla, QtTest avisará con XPASS y habrá que quitar la marca.

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "backend/PortAudioBackend.h"

#include "TestAudio.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>

class TstResponsiveness : public QObject
{
    Q_OBJECT

private:
    static constexpr qint64 k_TargetStallMs = 50;
    static constexpr int k_PresetChannels = 12;

    QTemporaryDir m_dir;
    QString m_longTrack;
    QStringList m_tracksA;
    QStringList m_tracksB;

    // Ejecuta `op` dentro del bucle de eventos y devuelve el peor bloqueo en ms:
    // el mayor hueco entre latidos de 5 ms o, si es mayor, lo que tarda la
    // propia llamada a `op`. Lo segundo importa porque el cambio de preset
    // llama a processEvents(ExcludeUserInputEvents): la ventana se repinta,
    // pero no atiende clics ni teclas hasta que la llamada vuelve. `done`
    // indica cuándo ha terminado una operación asíncrona.
    static qint64 maxStallMs(const std::function<void()>& op,
                             const std::function<bool()>& done = {}, int timeoutMs = 60000)
    {
        QElapsedTimer clock;
        qint64 last = 0;
        qint64 worst = 0;
        QTimer beat;
        beat.setInterval(5);
        beat.setTimerType(Qt::PreciseTimer);
        QObject::connect(&beat, &QTimer::timeout, [&]() {
            const qint64 now = clock.elapsed();
            worst = std::max(worst, now - last);
            last = now;
        });

        QEventLoop loop;
        bool ran = false;
        qint64 opMs = 0;
        QTimer poll;
        poll.setInterval(10);
        QObject::connect(&poll, &QTimer::timeout, [&]() {
            if (ran && (!done || done())) loop.quit();
        });
        QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);

        clock.start();
        beat.start();
        poll.start();
        QTimer::singleShot(30, [&]() {
            QElapsedTimer opClock;
            opClock.start();
            op();
            opMs = opClock.elapsed();
            ran = true;
        });
        loop.exec();
        // Unos latidos más para registrar el hueco final.
        QTest::qWait(30);
        return std::max(worst, opMs);
    }

private slots:
    void initTestCase();
    void bindLongTrack_shouldNotFreezeUi();
    void presetSwitch_shouldNotFreezeUi();
};

void TstResponsiveness::initTestCase()
{
    QVERIFY(m_dir.isValid());
    // Una pista de 10 minutos (como una ambientación larga) y dos juegos de 12
    // pistas de 30 s para los presets.
    m_longTrack = m_dir.filePath(QStringLiteral("long.wav"));
    QVERIFY(testaudio::writeToneWav(m_longTrack, 600.0, 44100));
    for (int i = 0; i < k_PresetChannels; ++i) {
        const QString a = m_dir.filePath(QStringLiteral("a%1.wav").arg(i));
        const QString b = m_dir.filePath(QStringLiteral("b%1.wav").arg(i));
        QVERIFY(testaudio::writeToneWav(a, 30.0, 44100, 2, 220.0 + i * 10));
        QVERIFY(testaudio::writeToneWav(b, 30.0, 44100, 2, 330.0 + i * 10));
        m_tracksA << a;
        m_tracksB << b;
    }
}

void TstResponsiveness::bindLongTrack_shouldNotFreezeUi()
{
    PortAudioBackend backend;       // sin initialize(): no hace falta dispositivo
    backend.setDecodeCacheBytes(0); // carga en frío, como la primera vez
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);

    const qint64 stall = maxStallMs([&]() { QVERIFY(engine.bindTrack(0, m_longTrack)); },
                                    [&]() { return engine.channelAt(0)->hasTrack(); });
    qInfo("bind 10 min track: main thread blocked for %lld ms (target %lld ms)", stall,
          k_TargetStallMs);
    QEXPECT_FAIL("", "Decodificación síncrona en el hilo principal; se corrige en la fase 2",
                 Continue);
    QVERIFY2(stall <= k_TargetStallMs, qPrintable(QStringLiteral("%1 ms").arg(stall)));
}

void TstResponsiveness::presetSwitch_shouldNotFreezeUi()
{
    PortAudioBackend backend;
    backend.setDecodeCacheBytes(0);
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    QCOMPARE(engine.channelCount(), k_PresetChannels);

    // Preset 1: juego A; preset 2: juego B.
    for (int i = 0; i < k_PresetChannels; ++i) QVERIFY(engine.bindTrack(i, m_tracksA.at(i)));
    presets.selectPreset(1);
    for (int i = 0; i < k_PresetChannels; ++i) QVERIFY(engine.bindTrack(i, m_tracksB.at(i)));

    const qint64 stall =
        maxStallMs([&]() { presets.selectPreset(0); }, [&]() { return !presets.loading(); });
    QCOMPARE(engine.channelAt(0)->filePath(), m_tracksA.at(0));
    qInfo("switch preset with %d new tracks: main thread blocked for %lld ms (target %lld ms)",
          k_PresetChannels, stall, k_TargetStallMs);
    QEXPECT_FAIL("", "El cambio de preset decodifica en el hilo principal; se corrige en la fase 2",
                 Continue);
    QVERIFY2(stall <= k_TargetStallMs, qPrintable(QStringLiteral("%1 ms").arg(stall)));
}

QTEST_GUILESS_MAIN(TstResponsiveness)
#include "tst_responsiveness.moc"
