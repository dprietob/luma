// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Mesa de control (fase 9): protocolo 2, gestor de superficies (sets,
// recogida, pulsaciones largas, mapa y calibración) y publicador de estado,
// con un transporte simulado en lugar del puerto serie.

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "UndoManager.h"
#include "control/ControlCommands.h"
#include "control/ControlSurfaceManager.h"
#include "control/SurfaceFeedback.h"
#include "control/SurfaceProtocol.h"
#include "control/SurfaceTransport.h"
#include "cues/CueList.h"
#include "dsp/FaderLaw.h"
#include "flows/FlowManager.h"

#include "MockAudioBackend.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

#include "control/SerialSurface.h"

// Transporte de pruebas: guarda lo enviado y deja inyectar líneas.
class MockSurfaceTransport final : public SurfaceTransport
{
    Q_OBJECT

public:
    using SurfaceTransport::SurfaceTransport;
    void setPort(const QString& port) override { wanted = port; }
    void start() override { started = true; }
    void stop() override
    {
        started = false;
        if (open) disconnectNow();
    }
    void send(const QByteArray& data) override { sent += data; }
    bool isOpen() const override { return open; }
    QString openPort() const override { return open ? QStringLiteral("/dev/ttyACM0") : QString(); }

    void connectNow()
    {
        open = true;
        emit openChanged(true, QStringLiteral("/dev/ttyACM0"));
    }
    void disconnectNow()
    {
        open = false;
        emit openChanged(false, QStringLiteral("/dev/ttyACM0"));
    }
    void receive(const QByteArray& line) { emit lineReceived(line); }
    // Líneas enviadas desde la última llamada.
    QList<QByteArray> take()
    {
        QList<QByteArray> lines = sent.split('\n');
        lines.removeAll(QByteArray());
        sent.clear();
        return lines;
    }

    QString wanted;
    bool started { false };
    bool open { false };
    QByteArray sent;
};

namespace {
QByteArray findLine(const QList<QByteArray>& lines, const QByteArray& prefix)
{
    for (auto it = lines.crbegin(); it != lines.crend(); ++it)
        if (it->startsWith(prefix)) return *it;
    return {};
}
int raw(double position) { return static_cast<int>(std::lround(position * surface::k_AnalogMax)); }
} // namespace

class TstSurface : public QObject
{
    Q_OBJECT

    struct Rig
    {
        MockAudioBackend backend;
        MasterBus master { &backend };
        TrackLibrary lib;
        AudioEngine engine { &backend, &master, &lib };
        PresetManager presets { &engine, &master };
        FlowManager flows { &engine, &presets, &backend };
        CueList cues { &engine, &presets, &flows };
        UndoManager undo;
        ControlCommands cmd { &engine, &presets, &cues, &flows, &undo };
        MockSurfaceTransport transport;
        ControlSurfaceManager surface { &transport, &cmd, &engine, &presets, &cues };

        Rig()
        {
            engine.setChannelCount(12);
            surface.setEnabled(true);
        }
        void hello()
        {
            transport.connectNow();
            transport.receive("HELLO 2 8");
        }
        AudioChannel* ch(int i) { return engine.channelAt(i); }
        // Mueve un potenciómetro en pasos, como un fader real.
        void slide(int id, double from, double to, int steps = 20)
        {
            for (int i = 0; i <= steps; ++i)
                transport.receive(surface::analog(id, raw(from + (to - from) * i / steps)));
        }
    };

private slots:
    void protocol_incoming_validAndInvalid();
    void protocol_outgoing_roundTrip();
    void handshake_shouldWelcome_andPublishState();
    void wrongVersion_shouldNotConnect();
    void fader_shouldNeedPickup_beforeActing();
    void pan_shouldFollowDial_withCenterDetent();
    void set_shouldShiftStrips_andResetPickup();
    void presetChange_shouldRequirePickupAgain();
    void buttons_shouldDriveCommands();
    void longPress_shouldChangePreset_onlyAfterHold();
    void functionButton_shortOn_longOff();
    void disconnect_shouldNotTouchAudio_andRequirePickup();
    void heartbeat_timeoutAndRecovery();
    void learn_shouldReassignControls();
    void calibration_shouldScaleAndInvert();
    void feedback_shouldSendOnlyChanges();
    void settings_shouldPersist();
    void serialSurface_shouldTalkOverPty();
};

void TstSurface::protocol_incoming_validAndInvalid()
{
    using surface::Incoming;
    QCOMPARE(surface::parseIncoming("HELLO 2 8\r\n").type, Incoming::Hello);
    QCOMPARE(surface::parseIncoming("HELLO 2 8").channels, 8);
    QCOMPARE(surface::parseIncoming("A3:2730").type, Incoming::Analog);
    QCOMPARE(surface::parseIncoming("A3:2730").value, 2730);
    QCOMPARE(surface::parseIncoming("B12:1").type, Incoming::Button);
    QCOMPARE(surface::parseIncoming("B12:0").value, 0);
    QCOMPARE(surface::parseIncoming(" HB ").type, Incoming::Heartbeat);
    for (const char* bad : { "", "HELLO", "HELLO x 8", "HELLO 2 0", "A3", "A3:", "A:5", "A3:4096",
                             "A3:-1", "B1:2", "Bx:1", "A3:12a", "Z1:1", "A999:1", "garbage\x01" })
        QCOMPARE(surface::parseIncoming(bad).type, Incoming::Invalid);
    QCOMPARE(surface::parseIncoming(QByteArray(400, 'A')).type, Incoming::Invalid);
}

void TstSurface::protocol_outgoing_roundTrip()
{
    using surface::Outgoing;
    Outgoing m = surface::parseOutgoing(surface::name(1, QStringLiteral("Ambiente\nbar: ñ")));
    QCOMPARE(m.type, Outgoing::Name);
    QCOMPARE(m.text, QStringLiteral("Ambiente bar: ñ"));
    m = surface::parseOutgoing(surface::color(1, QColor(0x60, 0xA5, 0xFA)));
    QCOMPARE(m.type, Outgoing::Color);
    QCOMPARE(surface::color(1, QColor(0x60, 0xA5, 0xFA)), QByteArray("R1:60A5FA\n"));
    m = surface::parseOutgoing(surface::state(3, 2, QStringLiteral("EL")));
    QCOMPARE(m.type, Outgoing::State);
    QCOMPARE(m.state, 2);
    QCOMPARE(m.flags, QStringLiteral("EL"));
    QCOMPARE(surface::parseOutgoing("S1:1").type, Outgoing::State);
    QCOMPARE(surface::parseOutgoing("S1:1,X").type, Outgoing::Invalid);
    m = surface::parseOutgoing(surface::time(2, 830, 2340));
    QCOMPARE(m.a, 830);
    QCOMPARE(m.b, 2340);
    m = surface::parseOutgoing(surface::level(1, -60, 60));
    QCOMPARE(m.type, Outgoing::Level);
    QCOMPARE(m.a, -60);
    m = surface::parseOutgoing(surface::pickup(5, 1, 0));
    QCOMPARE(m.type, Outgoing::Pickup);
    QCOMPARE(m.a, 1);
    m = surface::parseOutgoing(surface::line(2, QStringLiteral("4 · Fuera la lluvia")));
    QCOMPARE(m.type, Outgoing::Line);
    QCOMPARE(m.strip, 2);
    m = surface::parseOutgoing(
        surface::status(1, QStringLiteral("P1 Acto 1, escena 2"), -14, true));
    QCOMPARE(m.type, Outgoing::Status);
    QCOMPARE(m.preset, QStringLiteral("P1 Acto 1, escena 2"));
    QCOMPARE(m.masterDb, -14);
    QVERIFY(m.showMode);
    QCOMPARE(surface::parseOutgoing(surface::brightness(8)).a, 8);
    QCOMPARE(surface::parseOutgoing(surface::welcome()).type, Outgoing::Welcome);
    QCOMPARE(surface::parseOutgoing("K1:2,0").type, Outgoing::Invalid);
    QCOMPARE(surface::parseOutgoing("G4:1,P1,x,1").type, Outgoing::Invalid);
}

void TstSurface::handshake_shouldWelcome_andPublishState()
{
    Rig r;
    QVERIFY(r.transport.started);
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Searching));
    r.transport.connectNow();
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Opened));
    r.transport.receive("garbage");
    r.transport.receive("HELLO 2 8");
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Connected));
    QCOMPARE(r.surface.stripCount(), 8);
    const QList<QByteArray> lines = r.transport.take();
    QCOMPARE(lines.first(), QByteArray("WELCOME 2"));
    QVERIFY(lines.contains("I:10"));
    QCOMPARE(findLine(lines, "N1:"), QByteArray("N1:") + r.ch(0)->name().toUtf8());
    QCOMPARE(findLine(lines, "S1:"), QByteArray("S1:0")); // sin pista
    QVERIFY(!findLine(lines, "N8:").isEmpty());
    QVERIFY(!findLine(lines, "G4:1,P1 ").isEmpty());
    QVERIFY(!findLine(lines, "T1:").isEmpty());
    r.transport.receive("HB");
    QVERIFY(r.transport.take().contains("HB"));

    // La mesa manda todas sus posiciones al ser aceptada: eso no cambia nada,
    // aunque algún control coincida con el valor actual.
    QSignalSpy executed(&r.cmd, &ControlCommands::commandExecuted);
    for (int s = 0; s < 8; ++s) {
        r.transport.receive(
            surface::analog(s, raw(dsp::fader::positionForGain(r.ch(s)->volume()))));
        r.transport.receive(surface::analog(16 + s, 2048));
    }
    r.transport.receive(surface::analog(8, 3200));
    QCOMPARE(executed.size(), 0);
}

void TstSurface::wrongVersion_shouldNotConnect()
{
    Rig r;
    r.transport.connectNow();
    r.transport.receive("HELLO 1 8");
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Incompatible));
    QVERIFY(!r.transport.take().contains("WELCOME 2"));
    const float before = r.ch(0)->volume();
    r.transport.receive("A0:4095");
    QCOMPARE(r.ch(0)->volume(), before);
}

void TstSurface::fader_shouldNeedPickup_beforeActing()
{
    Rig r;
    r.ch(0)->setVolume(dsp::fader::gainForPosition(0.5));
    r.hello();
    // La mesa manda su posición: el fader está abajo, lejos del valor actual.
    r.transport.receive(surface::analog(0, 0));
    const float start = r.ch(0)->volume();
    QCOMPARE(r.surface.faderDirection(1), 1); // hay que subirlo
    r.transport.take();
    r.surface.findChild<SurfaceFeedback*>()->flush();
    QCOMPARE(findLine(r.transport.take(), "K1:"), QByteArray("K1:1,0"));

    r.slide(0, 0.0, 0.3);
    QCOMPARE(r.ch(0)->volume(), start); // aún sin recoger
    r.slide(0, 0.3, 0.7);               // cruza 0,5: recoge
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 0.7) < 0.01);
    QCOMPARE(r.surface.faderDirection(1), 0);

    // La interfaz cambia el volumen: hay que recogerlo otra vez.
    r.cmd.setVolume(0, dsp::fader::gainForPosition(0.2));
    QCOMPARE(r.surface.faderDirection(1), -1);
    r.slide(0, 0.7, 0.6, 2);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 0.2) < 0.01);

    // Master: igual.
    r.master.setChannelMasterVolume(dsp::fader::gainForPosition(0.8));
    r.slide(8, 0.0, 0.5);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.master.channelMasterVolume()) - 0.8) < 0.01);
    r.slide(8, 0.5, 0.9);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.master.channelMasterVolume()) - 0.9) < 0.01);
}

void TstSurface::pan_shouldFollowDial_withCenterDetent()
{
    Rig r;
    r.hello();
    r.slide(16, 0.5, 1.0); // dial 1: empieza en el centro (recogido)
    QVERIFY(std::abs(r.ch(0)->pan() - 1.0f) < 0.01f);
    r.slide(16, 1.0, 0.51);
    QCOMPARE(r.ch(0)->pan(), 0.0f); // retén central
    r.slide(16, 0.51, 0.0);
    QVERIFY(std::abs(r.ch(0)->pan() + 1.0f) < 0.01f);
}

void TstSurface::set_shouldShiftStrips_andResetPickup()
{
    Rig r;
    r.hello();
    QCOMPARE(r.surface.setCount(), 2); // 12 canales
    QCOMPARE(r.surface.channelForStrip(1), 0);
    r.transport.receive(surface::button(32 + 41, true)); // SET+
    r.transport.receive(surface::button(32 + 41, false));
    QCOMPARE(r.surface.currentSet(), 1);
    QCOMPARE(r.surface.channelForStrip(1), 8);
    QCOMPARE(r.surface.channelForStrip(5), -1);          // más allá del canal 12
    r.transport.receive(surface::button(32 + 41, true)); // no hay set 3
    QCOMPARE(r.surface.currentSet(), 1);

    // En el set 2 la tira 1 es el canal 9 y su M lo silencia a él.
    r.transport.receive(surface::button(32, true));
    QVERIFY(r.ch(8)->muted());
    QVERIFY(!r.ch(0)->muted());

    // Orden visible distinto: la tira sigue lo que se ve.
    QVariantList order;
    for (int i = 11; i >= 0; --i) order.append(i);
    r.engine.setChannelOrder(order);
    r.transport.receive(surface::button(32 + 40, true)); // SET−
    QCOMPARE(r.surface.channelForStrip(1), 11);
}

void TstSurface::presetChange_shouldRequirePickupAgain()
{
    Rig r;
    r.hello();
    r.ch(0)->setVolume(dsp::fader::gainForPosition(0.5));
    r.slide(0, 0.4, 0.6); // recogido en 0,6
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 0.6) < 0.01);
    r.cmd.selectPreset(1); // el preset 2 trae otro volumen
    r.ch(0)->setVolume(dsp::fader::gainForPosition(0.3));
    r.slide(0, 0.6, 0.65, 2);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 0.3) < 0.01);
    QCOMPARE(r.surface.faderDirection(1), -1);
}

void TstSurface::buttons_shouldDriveCommands()
{
    Rig r;
    r.hello();
    const int strip3 = 32 + 2 * 5;
    r.transport.receive(surface::button(strip3 + 0, true)); // M
    r.transport.receive(surface::button(strip3 + 0, false));
    QVERIFY(r.ch(2)->muted());
    r.transport.receive(surface::button(strip3 + 1, true)); // S
    QVERIFY(r.ch(2)->solo());
    r.transport.receive(surface::button(strip3 + 2, true)); // PFL
    QVERIFY(r.ch(2)->pfl());
    r.transport.receive(surface::button(strip3 + 0, true)); // M otra vez
    QVERIFY(!r.ch(2)->muted());

    QSignalSpy executed(&r.cmd, &ControlCommands::commandExecuted);
    r.transport.receive(surface::button(32 + 47, true)); // PÁNICO
    r.transport.receive(surface::button(80, true));      // pedal
    r.transport.receive(surface::button(32 + 45, true)); // BACK
    QStringList names;
    for (const auto& args : executed) names << args.at(0).toString();
    QVERIFY(names.contains(QStringLiteral("panic")));
    QCOMPARE(r.backend.panicCount, 1);
    // Un botón sin función no hace nada.
    r.transport.receive(surface::button(200, true));
}

void TstSurface::longPress_shouldChangePreset_onlyAfterHold()
{
    Rig r;
    r.surface.setPresetHoldMs(150);
    r.hello();
    const int pstNext = 32 + 44;
    QCOMPARE(r.presets.activePreset(), 0);
    // Pulsación corta: nada.
    r.transport.receive(surface::button(pstNext, true));
    QVERIFY(!r.surface.holdText().isEmpty());
    r.transport.receive(surface::button(pstNext, false));
    QTest::qWait(250);
    QCOMPARE(r.presets.activePreset(), 0);
    // Mantenida: cambia al llegar al tiempo, sin esperar a soltar.
    r.transport.receive(surface::button(pstNext, true));
    QTRY_COMPARE_WITH_TIMEOUT(r.presets.activePreset(), 1, 1000);
    QVERIFY(r.surface.holdText().isEmpty());
    r.transport.receive(surface::button(pstNext, false));
    // PST− en el primero no baja de 0.
    r.cmd.selectPreset(0);
    r.transport.receive(surface::button(32 + 43, true));
    QTest::qWait(250);
    QCOMPARE(r.presets.activePreset(), 0);
}

void TstSurface::functionButton_shortOn_longOff()
{
    Rig r;
    r.surface.setExitHoldMs(300);
    r.hello();
    const int fn = 32 + 42;
    r.transport.receive(surface::button(fn, true));
    r.transport.receive(surface::button(fn, false));
    QVERIFY(r.cmd.showMode());
    // Corta con el modo activo: no lo quita.
    r.transport.receive(surface::button(fn, true));
    QVERIFY(!r.surface.holdText().isEmpty());
    r.transport.receive(surface::button(fn, false));
    QVERIFY(r.cmd.showMode());
    // Larga: lo quita.
    r.transport.receive(surface::button(fn, true));
    QTRY_VERIFY_WITH_TIMEOUT(!r.cmd.showMode(), 1000);
    r.transport.receive(surface::button(fn, false));
    QVERIFY(!r.cmd.showMode());

    // En modo función la mesa sigue mandando lo de directo.
    r.cmd.setShowMode(true);
    r.transport.receive(surface::button(32, true));
    QVERIFY(r.ch(0)->muted());
}

void TstSurface::disconnect_shouldNotTouchAudio_andRequirePickup()
{
    Rig r;
    r.hello();
    r.ch(1)->setVolume(dsp::fader::gainForPosition(0.5));
    r.slide(1, 0.45, 0.6);
    const float vol = r.ch(1)->volume();
    r.cmd.play(1);
    const bool playing = r.ch(1)->isPlaying();
    const int stoppedBefore = r.backend.lastStopped;
    r.transport.disconnectNow();
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Searching));
    QCOMPARE(r.ch(1)->volume(), vol);
    QCOMPARE(r.ch(1)->isPlaying(), playing);
    QCOMPARE(r.backend.lastStopped, stoppedBefore);
    QCOMPARE(r.backend.panicCount, 0);

    // Al volver, el fader está en otro sitio: no salta.
    r.hello();
    r.transport.receive(surface::analog(1, raw(0.1)));
    QCOMPARE(r.ch(1)->volume(), vol);
    QCOMPARE(r.surface.faderDirection(2), 1);
}

void TstSurface::heartbeat_timeoutAndRecovery()
{
    Rig r;
    r.hello();
    QTRY_COMPARE_WITH_TIMEOUT(r.surface.status(), int(ControlSurfaceManager::NoResponse),
                              ControlSurfaceManager::k_TimeoutMs + 1500);
    r.transport.take();
    r.transport.receive("HB");
    QCOMPARE(r.surface.status(), int(ControlSurfaceManager::Connected));
    const QList<QByteArray> lines = r.transport.take();
    QVERIFY(!findLine(lines, "N1:").isEmpty()); // vuelve a mandar todo
}

void TstSurface::learn_shouldReassignControls()
{
    Rig r;
    r.hello();
    r.surface.learn(QStringLiteral("go"));
    QCOMPARE(r.surface.learning(), QStringLiteral("go"));
    r.transport.receive(surface::button(13, true));
    QVERIFY(r.surface.learning().isEmpty());
    QCOMPARE(r.surface.map().value(QStringLiteral("B13")), QStringLiteral("go"));
    QVERIFY(!r.surface.map().contains(QStringLiteral("B%1").arg(32 + 46)));

    // Potenciómetro: hace falta moverlo de verdad.
    r.transport.receive(surface::analog(30, 1000));
    r.surface.learn(QStringLiteral("fader2"));
    r.transport.receive(surface::analog(30, 1100)); // ruido: no basta
    QCOMPARE(r.surface.learning(), QStringLiteral("fader2"));
    r.transport.receive(surface::analog(30, 2500));
    QCOMPARE(r.surface.map().value(QStringLiteral("A30")), QStringLiteral("fader2"));
    QVERIFY(!r.surface.map().contains(QStringLiteral("A1")));

    r.surface.resetMap();
    QCOMPARE(r.surface.map(), ControlSurfaceManager::defaultMap());

    QTemporaryDir dir;
    const QUrl file = QUrl::fromLocalFile(dir.filePath(QStringLiteral("mesa.json")));
    r.surface.learn(QStringLiteral("panic"));
    r.transport.receive(surface::button(99, true));
    QVERIFY(r.surface.exportMap(file));
    r.surface.resetMap();
    QVERIFY(r.surface.importMap(file));
    QCOMPARE(r.surface.map().value(QStringLiteral("B99")), QStringLiteral("panic"));
}

void TstSurface::calibration_shouldScaleAndInvert()
{
    Rig r;
    r.hello();
    // Fader 1 que solo llega de 200 a 3900; fader 2 montado al revés.
    r.transport.receive(surface::analog(0, 200));
    r.transport.receive(surface::analog(1, 3900));
    r.surface.startCalibration();
    QCOMPARE(r.surface.calibrationStep(), 1);
    r.surface.nextCalibrationStep();
    r.transport.receive(surface::analog(0, 3900));
    r.transport.receive(surface::analog(1, 200));
    r.surface.nextCalibrationStep();
    QCOMPARE(r.surface.calibrationStep(), 0);
    QVERIFY(r.surface.calibrated());

    r.ch(0)->setVolume(dsp::fader::gainForPosition(1.0));
    r.ch(1)->setVolume(dsp::fader::gainForPosition(1.0));
    r.transport.receive(surface::analog(0, 3900)); // arriba del todo
    r.transport.receive(surface::analog(1, 200));  // al revés: también arriba
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 1.0) < 1e-6);
    r.transport.receive(surface::analog(0, 3000));
    r.transport.receive(surface::analog(1, 1100));
    const double p0 = dsp::fader::positionForGain(r.ch(0)->volume());
    const double p1 = dsp::fader::positionForGain(r.ch(1)->volume());
    QVERIFY(std::abs(p0 - (3000.0 - 200) / 3700) < 0.01);
    QVERIFY(std::abs(p1 - (3900.0 - 1100) / 3700) < 0.01);

    r.surface.resetCalibration();
    QVERIFY(!r.surface.calibrated());
}

void TstSurface::feedback_shouldSendOnlyChanges()
{
    Rig r;
    r.hello();
    auto* feedback = r.surface.findChild<SurfaceFeedback*>();
    QVERIFY(feedback);
    r.transport.take();
    feedback->flush();
    QVERIFY(r.transport.take().isEmpty()); // nada ha cambiado

    r.cmd.setChannelName(0, QStringLiteral("Lluvia"));
    r.cmd.toggleMute(0);
    r.cmd.setOutput(0, 1);
    feedback->flush();
    QList<QByteArray> lines = r.transport.take();
    QCOMPARE(findLine(lines, "N1:"), QByteArray("N1:Lluvia"));
    QCOMPARE(findLine(lines, "S1:"), QByteArray("S1:0,AM"));
    QVERIFY(findLine(lines, "N2:").isEmpty());

    r.cmd.setShowMode(true);
    feedback->flush();
    QVERIFY(findLine(r.transport.take(), "G4:").endsWith(",1"));
    r.cmd.setShowMode(false);

    // Cue en espera en la pantalla general.
    r.cmd.addCue(QVariantMap { { QStringLiteral("name"), QStringLiteral("Fuera la lluvia") },
                               { QStringLiteral("notes"), QStringLiteral("Con la luz azul") } });
    feedback->flush();
    lines = r.transport.take();
    QCOMPARE(findLine(lines, "G2:"), QByteArray("G2:1 · Fuera la lluvia"));
    QCOMPARE(findLine(lines, "G3:"), QByteArray("G3:Con la luz azul"));

    r.surface.testDisplays();
    lines = r.transport.take();
    QCOMPARE(findLine(lines, "N1:"), QByteArray("N1:Test 1"));
    QVERIFY(r.surface.testing());
}

void TstSurface::settings_shouldPersist()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("luma.conf"));
    {
        QSettings settings(path, QSettings::IniFormat);
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        FlowManager flows(&engine, &presets, &backend);
        CueList cues(&engine, &presets, &flows);
        UndoManager undo;
        ControlCommands cmd(&engine, &presets, &cues, &flows, &undo);
        MockSurfaceTransport transport;
        ControlSurfaceManager surface(&transport, &cmd, &engine, &presets, &cues, &settings);
        surface.setEnabled(true);
        surface.setPort(QStringLiteral("/dev/ttyACM3"));
        surface.setPresetHoldMs(700);
        surface.setExitHoldMs(2500);
        surface.setBrightness(4);
        surface.setDeadzone(30);
        transport.connectNow();
        transport.receive("HELLO 2 8");
        surface.learn(QStringLiteral("go"));
        transport.receive(surface::button(5, true));
    }
    QSettings settings(path, QSettings::IniFormat);
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    FlowManager flows(&engine, &presets, &backend);
    CueList cues(&engine, &presets, &flows);
    UndoManager undo;
    ControlCommands cmd(&engine, &presets, &cues, &flows, &undo);
    MockSurfaceTransport transport;
    ControlSurfaceManager surface(&transport, &cmd, &engine, &presets, &cues, &settings);
    surface.start();
    QVERIFY(surface.enabled());
    QVERIFY(transport.started);
    QCOMPARE(transport.wanted, QStringLiteral("/dev/ttyACM3"));
    QCOMPARE(surface.presetHoldMs(), 700);
    QCOMPARE(surface.exitHoldMs(), 2500);
    QCOMPARE(surface.brightness(), 4);
    QCOMPARE(surface.deadzone(), 30);
    QCOMPARE(surface.map().value(QStringLiteral("B5")), QStringLiteral("go"));
}

void TstSurface::serialSurface_shouldTalkOverPty()
{
    // El mismo camino que el simulador: un pseudoterminal en lugar de la Pico.
    const int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    QVERIFY(master >= 0);
    QVERIFY(grantpt(master) == 0 && unlockpt(master) == 0);
    const QString slave = QString::fromLocal8Bit(ptsname(master));
    termios tio {};
    tcgetattr(master, &tio);
    cfmakeraw(&tio);
    tcsetattr(master, TCSANOW, &tio);

    SerialSurface serial;
    QSignalSpy opened(&serial, &SurfaceTransport::openChanged);
    QSignalSpy lines(&serial, &SurfaceTransport::lineReceived);
    serial.setPort(slave);
    serial.start();
    QTRY_VERIFY_WITH_TIMEOUT(serial.isOpen(), 3000);
    QCOMPARE(serial.openPort(), slave);

    // Mesa → Luma, en trozos y con una línea basura.
    const QByteArray in = "HEL";
    QCOMPARE(::write(master, in.constData(), in.size()), in.size());
    const QByteArray rest = "LO 2 8\nnoise\nA3:100\n";
    QCOMPARE(::write(master, rest.constData(), rest.size()), rest.size());
    QTRY_COMPARE_WITH_TIMEOUT(lines.size(), 3, 3000);
    QCOMPARE(lines.at(0).at(0).toByteArray(), QByteArray("HELLO 2 8"));
    QCOMPARE(lines.at(2).at(0).toByteArray(), QByteArray("A3:100"));

    // Luma → mesa.
    serial.send("WELCOME 2\n");
    QByteArray got;
    QTRY_VERIFY_WITH_TIMEOUT(
        [&]() {
            char buf[64];
            const ssize_t n = ::read(master, buf, sizeof buf);
            if (n > 0) got.append(buf, n);
            return got.contains("WELCOME 2\n");
        }(),
        3000);

    // Se cierra el otro extremo: el puerto se da por perdido y no se cuelga.
    ::close(master);
    serial.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!serial.isOpen(), 3000);
}

QTEST_MAIN(TstSurface)
#include "tst_surface.moc"
