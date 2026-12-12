// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Control externo (fase 5): códec OSC, espacio de direcciones /luma/…, envío y
// respuesta por un socket UDP local, asignaciones MIDI con aprendizaje y
// recogida de faders. MIDI se prueba inyectando mensajes (handleMidi): el
// secuenciador ALSA no existe en todas las máquinas de pruebas.

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "UndoManager.h"
#include "control/ControlCommands.h"
#include "control/ExternalControl.h"
#include "control/MidiInput.h"
#include "control/OscCodec.h"
#include "cues/CueList.h"
#include "dsp/FaderLaw.h"
#include "flows/FlowManager.h"

#include "MockAudioBackend.h"

#include <QNetworkDatagram>
#include <QRandomGenerator>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QtTest>

class TstExternal : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString makeFile(const QString& name)
    {
        const QString path = m_dir.filePath(name);
        QFile f(path);
        [[maybe_unused]] const bool ok = f.open(QIODevice::WriteOnly);
        return path;
    }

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
        ExternalControl ext { &cmd, &engine, &presets, &cues };

        Rig() { backend.rampTimeScale = 0.02; }
        AudioChannel* ch(int i) { return engine.channelAt(i); }
    };

    void bindTracks(Rig& r, int count)
    {
        for (int i = 0; i < count; ++i)
            QVERIFY(r.engine.bindTrack(i, makeFile(QStringLiteral("t%1.wav").arg(i))));
        QTRY_VERIFY(r.ch(count - 1)->isReady());
    }

    static QVariantMap playCue(int channel)
    {
        return { { QStringLiteral("action"), CueList::ActionPlay },
                 { QStringLiteral("channel"), channel } };
    }

    static quint16 freePort()
    {
        QUdpSocket probe;
        probe.bind(QHostAddress::LocalHost, 0);
        return probe.localPort();
    }

    static QVariantMap binding(const QString& kind, int number, const QString& action,
                               int target = 1, int channel = 0)
    {
        return { { QStringLiteral("kind"), kind },
                 { QStringLiteral("number"), number },
                 { QStringLiteral("action"), action },
                 { QStringLiteral("target"), target },
                 { QStringLiteral("channel"), channel } };
    }

private slots:
    void codec_shouldRoundTripAllTypes();
    void codec_shouldReadNestedBundles();
    void codec_shouldRejectMalformedPackets();
    void osc_shouldDriveCuesAndPresets();
    void osc_shouldDriveChannels();
    void osc_shouldIgnoreButtonRelease();
    void osc_shouldRejectUnknownAddresses();
    void udp_shouldReceiveAndSendFeedback();
    void midi_shouldTriggerNotesCcAndProgramChanges();
    void midi_faderShouldPickUpBeforeActing();
    void midi_shouldLearnTheNextMessage();
    void midi_targetZero_shouldUseSelectedChannel();
    void settings_shouldPersist();
    void midiInput_shouldFailGracefully_withoutSequencer();
};

void TstExternal::codec_shouldRoundTripAllTypes()
{
    const QVariantList args { 42,
                              0.5,
                              QStringLiteral("Lluvia ñ"),
                              true,
                              false,
                              QByteArray("\x01\x02\x03", 3),
                              qlonglong(1) << 40,
                              QVariant() };
    const QByteArray packet = osc::encode(QStringLiteral("/luma/test"), args);
    QCOMPARE(packet.size() % 4, 0);
    bool ok = false;
    const QList<osc::Message> msgs = osc::decode(packet, &ok);
    QVERIFY(ok);
    QCOMPARE(msgs.size(), 1);
    QCOMPARE(msgs.at(0).address, QStringLiteral("/luma/test"));
    const QVariantList& got = msgs.at(0).args;
    QCOMPARE(got.size(), args.size());
    QCOMPARE(got.at(0).toInt(), 42);
    QCOMPARE(got.at(1).toDouble(), 0.5);
    QCOMPARE(got.at(2).toString(), QStringLiteral("Lluvia ñ"));
    QCOMPARE(got.at(3).toBool(), true);
    QCOMPARE(got.at(4).toBool(), false);
    QCOMPARE(got.at(5).toByteArray(), QByteArray("\x01\x02\x03", 3));
    QCOMPARE(got.at(6).toLongLong(), qlonglong(1) << 40);
    QVERIFY(!got.at(7).isValid());

    // Cadena cuya longitud es múltiplo de 4: lleva 4 bytes de relleno.
    const QByteArray exact = osc::encode(QStringLiteral("/abc"));
    QCOMPARE(exact.size(), 12); // "/abc\0\0\0\0" + ",\0\0\0"
    QCOMPARE(osc::decode(exact).at(0).address, QStringLiteral("/abc"));
}

void TstExternal::codec_shouldReadNestedBundles()
{
    const auto element = [](const QByteArray& content) {
        QByteArray out(4, '\0');
        qToBigEndian<qint32>(static_cast<qint32>(content.size()), out.data());
        return out + content;
    };
    const QByteArray header = QByteArray("#bundle\0", 8) + QByteArray(8, '\0');
    const QByteArray inner = header + element(osc::encode(QStringLiteral("/luma/b")));
    const QByteArray outer =
        header + element(osc::encode(QStringLiteral("/luma/a"), { 1 })) + element(inner);
    bool ok = false;
    const QList<osc::Message> msgs = osc::decode(outer, &ok);
    QVERIFY(ok);
    QCOMPARE(msgs.size(), 2);
    QCOMPARE(msgs.at(0).address, QStringLiteral("/luma/a"));
    QCOMPARE(msgs.at(1).address, QStringLiteral("/luma/b"));
}

void TstExternal::codec_shouldRejectMalformedPackets()
{
    bool ok = true;
    QVERIFY(osc::decode(QByteArray(), &ok).isEmpty());
    QVERIFY(!ok);
    QVERIFY(osc::decode(QByteArray("/luma/go"), &ok).isEmpty()); // sin '\0' ni relleno
    QVERIFY(!ok);
    QByteArray truncated = osc::encode(QStringLiteral("/luma/x"), { 1, 2 });
    truncated.chop(4);
    QVERIFY(osc::decode(truncated, &ok).isEmpty());
    QVERIFY(!ok);
    QByteArray unknownTag = osc::encode(QStringLiteral("/luma/x"), { 1 });
    unknownTag[unknownTag.indexOf(",i") + 1] = 'Z';
    QVERIFY(osc::decode(unknownTag, &ok).isEmpty());
    QVERIFY(!ok);
    QByteArray badBundle = QByteArray("#bundle\0", 8) + QByteArray(8, '\0') +
                           QByteArray("\x00\x00\x01\x00", 4); // elemento más largo que el paquete
    (void)osc::decode(badBundle, &ok);
    QVERIFY(!ok);

    // Ruido aleatorio: nunca debe colgarse ni romperse.
    auto* rng = QRandomGenerator::global();
    for (int i = 0; i < 2000; ++i) {
        QByteArray noise(static_cast<int>(rng->bounded(4, 64)) & ~3, '\0');
        for (char& c : noise) c = static_cast<char>(rng->bounded(256));
        if (i % 2 == 0) noise[0] = '/';
        (void)osc::decode(noise, &ok);
    }
}

void TstExternal::osc_shouldDriveCuesAndPresets()
{
    Rig r;
    bindTracks(r, 3);
    for (int i = 0; i < 3; ++i) r.cues.addCue(playCue(i));

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/go"), {}));
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QCOMPARE(r.cues.standby(), 1);

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/cue/3/go"), {}));
    QTRY_VERIFY(r.ch(2)->isPlaying());
    QVERIFY(!r.ch(1)->isPlaying());

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/cue/2"), {}));
    QCOMPARE(r.cues.standby(), 1);
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/back"), {}));
    QCOMPARE(r.cues.standby(), 0);
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/cue/9/go"), {}));

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/stop"), {}));
    QTRY_VERIFY(!r.ch(0)->isPlaying() && !r.ch(2)->isPlaying());

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/preset/2"), {}));
    QCOMPARE(r.presets.activePreset(), 1);
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/preset/99"), {}));

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/panic"), {}));
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/cancel"), {}));
}

void TstExternal::osc_shouldDriveChannels()
{
    Rig r;
    bindTracks(r, 2);

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/play"), {}));
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/toggle"), {}));
    QTRY_VERIFY(!r.ch(0)->isPlaying());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/fadein"), {}));
    QTRY_VERIFY(r.ch(1)->isPlaying());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/fadeout"), {}));
    QTRY_VERIFY(!r.ch(1)->isPlaying());

    // Interruptores: sin argumento alternan, con 1/0 fijan.
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/mute"), {}));
    QVERIFY(r.ch(0)->muted());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/mute"), { 1 }));
    QVERIFY(r.ch(0)->muted());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/mute"), { 0.0 }));
    QVERIFY(!r.ch(0)->muted());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/solo"), { true }));
    QVERIFY(r.ch(1)->solo());
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/pfl"), {}));
    QVERIFY(r.ch(1)->pfl());

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/volume"), { -12.0 }));
    QVERIFY(std::abs(r.ch(0)->volumeDb() + 12.0f) < 0.01f);
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/1/fader"), { 0.5 }));
    QVERIFY(std::abs(r.ch(0)->volumeDb() - dsp::fader::dbForPosition(0.5)) < 0.01);
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/master/volume"), { -6 }));
    QVERIFY(std::abs(r.master.channelMasterVolumeDb() + 6.0f) < 0.01f);
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/channel/1/volume"), {})); // falta el valor

    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/select"), {}));
    QCOMPARE(r.cmd.selectedChannel(), 1);
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/previous"), {}));
    QCOMPARE(r.cmd.selectedChannel(), 0);
}

void TstExternal::osc_shouldIgnoreButtonRelease()
{
    Rig r;
    bindTracks(r, 2);
    r.cues.addCue(playCue(0));
    r.cues.addCue(playCue(1));
    // TouchOSC: 1 al pulsar, 0 al soltar → un solo GO.
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/go"), { 1.0 }));
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/go"), { 0.0 }));
    QCOMPARE(r.cues.standby(), 1);
    QVERIFY(r.ext.handleOsc(QStringLiteral("/luma/channel/2/play"), { 0 }));
    QVERIFY(!r.ch(1)->isPlaying());
}

void TstExternal::osc_shouldRejectUnknownAddresses()
{
    Rig r;
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/other/go"), {}));
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma"), {}));
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/fly"), {}));
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/channel/x/play"), {}));
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/channel/1/dance"), {}));
    QVERIFY(!r.ext.handleOsc(QStringLiteral("/luma/channel/99/play"), {}));
    // Todo queda en el monitor, marcado como no reconocido.
    QTRY_COMPARE(r.ext.monitor().size(), 6);
    QCOMPARE(r.ext.monitor().constFirst().toMap().value(QStringLiteral("handled")).toBool(), false);
}

void TstExternal::udp_shouldReceiveAndSendFeedback()
{
    Rig r;
    bindTracks(r, 2);
    r.cues.addCue(playCue(0));
    r.cues.addCue({ { QStringLiteral("action"), CueList::ActionPlay },
                    { QStringLiteral("channel"), 1 },
                    { QStringLiteral("name"), QStringLiteral("Tormenta") } });

    const quint16 port = freePort();
    QUdpSocket client;
    QVERIFY(client.bind(QHostAddress::LocalHost, 0));
    r.ext.setOscPort(port);
    r.ext.setOscEnabled(true);
    r.ext.setFeedbackEnabled(true);
    r.ext.setFeedbackHost(QStringLiteral("127.0.0.1"));
    r.ext.setFeedbackPort(client.localPort());
    r.ext.start();
    QVERIFY(r.ext.oscListening());

    QHash<QString, QVariantList> received;
    const auto drain = [&]() {
        while (client.hasPendingDatagrams()) {
            const QNetworkDatagram d = client.receiveDatagram();
            for (const osc::Message& m : osc::decode(d.data())) received.insert(m.address, m.args);
        }
    };
    const auto send = [&](const QString& address, const QVariantList& args = {}) {
        client.writeDatagram(osc::encode(address, args), QHostAddress::LocalHost, port);
    };

    // Al abrir se envía todo el estado.
    QTRY_VERIFY((drain(), received.contains(QStringLiteral("/luma/standby"))));
    QCOMPARE(received.value(QStringLiteral("/luma/standby")).at(0).toInt(), 1);
    QVERIFY(received.contains(QStringLiteral("/luma/channel/1/playing")));
    QVERIFY(received.contains(QStringLiteral("/luma/master/fader")));

    send(QStringLiteral("/luma/go"));
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QTRY_VERIFY(
        (drain(), received.value(QStringLiteral("/luma/channel/1/playing")).value(0).toInt() == 1));
    QTRY_VERIFY((drain(), received.value(QStringLiteral("/luma/standby")).value(1) ==
                              QStringLiteral("Tormenta")));

    // ping → pong al remitente.
    received.clear();
    send(QStringLiteral("/luma/ping"));
    QTRY_VERIFY((drain(), received.contains(QStringLiteral("/luma/pong"))));

    // Solo se envían cambios: sin cambios no llega nada nuevo.
    received.clear();
    QTest::qWait(300);
    drain();
    QVERIFY(received.isEmpty());
    // …salvo que se pida el estado completo.
    send(QStringLiteral("/luma/refresh"));
    QTRY_VERIFY((drain(), received.contains(QStringLiteral("/luma/preset"))));

    // Paquete basura: se registra y no rompe la escucha.
    client.writeDatagram(QByteArray("garbage!"), QHostAddress::LocalHost, port);
    send(QStringLiteral("/luma/channel/2/play"));
    QTRY_VERIFY(r.ch(1)->isPlaying());

    // Puerto ocupado: error visible, sin escuchar.
    QUdpSocket squatter;
    const quint16 busy = freePort();
    QVERIFY(squatter.bind(QHostAddress::Any, busy));
    r.ext.setOscPort(busy);
    QVERIFY(!r.ext.oscListening());
    QVERIFY(!r.ext.oscError().isEmpty());
    r.ext.setOscEnabled(false);
    QVERIFY(r.ext.oscError().isEmpty());
}

void TstExternal::midi_shouldTriggerNotesCcAndProgramChanges()
{
    Rig r;
    bindTracks(r, 3);
    for (int i = 0; i < 3; ++i) r.cues.addCue(playCue(i));

    r.ext.addMidiBinding(binding(QStringLiteral("note"), 60, QStringLiteral("go")));
    r.ext.addMidiBinding(binding(QStringLiteral("cc"), 20, QStringLiteral("togglePlay"), 3, 2));
    r.ext.addMidiBinding(binding(QStringLiteral("program"), 1, QStringLiteral("preset"), 2));

    QVERIFY(r.ext.handleMidi(MidiInput::NoteOn, 1, 60, 100));
    QCOMPARE(r.cues.standby(), 1);
    r.ext.handleMidi(MidiInput::NoteOff, 1, 60, 0); // soltar no dispara
    QCOMPARE(r.cues.standby(), 1);
    QVERIFY(!r.ext.handleMidi(MidiInput::NoteOn, 1, 61, 100)); // sin asignar

    // CC como botón: actúa al cruzar 64 hacia arriba, una vez por pulsación.
    QVERIFY(!r.ext.handleMidi(MidiInput::ControlChange, 1, 20, 127)); // canal MIDI equivocado
    QVERIFY(r.ext.handleMidi(MidiInput::ControlChange, 2, 20, 127));
    QTRY_VERIFY(r.ch(2)->isPlaying());
    r.ext.handleMidi(MidiInput::ControlChange, 2, 20, 127); // repetición: sin efecto
    r.ext.handleMidi(MidiInput::ControlChange, 2, 20, 0);
    QTest::qWait(50);
    QVERIFY(r.ch(2)->isPlaying());
    r.ext.handleMidi(MidiInput::ControlChange, 2, 20, 127);
    QTRY_VERIFY(!r.ch(2)->isPlaying());

    QVERIFY(r.ext.handleMidi(MidiInput::ProgramChange, 5, 1, 0));
    QCOMPARE(r.presets.activePreset(), 1);
}

void TstExternal::midi_faderShouldPickUpBeforeActing()
{
    Rig r;
    bindTracks(r, 1);
    r.ext.addMidiBinding(binding(QStringLiteral("cc"), 7, QStringLiteral("volume"), 1));
    QVERIFY(r.cmd.setVolumeDb(0, 0.0)); // posición ≈ 0,833
    const double start = dsp::fader::positionForGain(r.ch(0)->volume());

    // El fader físico está abajo: moverlo no debe tocar el volumen…
    r.ext.handleMidi(MidiInput::ControlChange, 1, 7, 10);
    r.ext.handleMidi(MidiInput::ControlChange, 1, 7, 40);
    QCOMPARE(dsp::fader::positionForGain(r.ch(0)->volume()), start);
    // …hasta que cruza el valor actual; desde ahí lo sigue.
    r.ext.handleMidi(MidiInput::ControlChange, 1, 7, 110);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 110 / 127.0) < 1e-3);
    r.ext.handleMidi(MidiInput::ControlChange, 1, 7, 64);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.ch(0)->volume()) - 64 / 127.0) < 1e-3);

    // Si otro mueve el volumen (interfaz, cue), hay que volver a recoger.
    QVERIFY(r.cmd.setVolumeDb(0, -40.0));
    const float moved = r.ch(0)->volume();
    r.ext.handleMidi(MidiInput::ControlChange, 1, 7, 100);
    QCOMPARE(r.ch(0)->volume(), moved);

    // Fader del master: sin recogida pendiente si ya coincide.
    r.ext.addMidiBinding(binding(QStringLiteral("cc"), 8, QStringLiteral("masterVolume"), 0));
    const int masterPos = static_cast<int>(
        std::round(dsp::fader::positionForGain(r.master.channelMasterVolume()) * 127.0));
    r.ext.handleMidi(MidiInput::ControlChange, 1, 8, masterPos);
    r.ext.handleMidi(MidiInput::ControlChange, 1, 8, masterPos - 20);
    QVERIFY(std::abs(dsp::fader::positionForGain(r.master.channelMasterVolume()) -
                     (masterPos - 20) / 127.0) < 1e-3);
}

void TstExternal::midi_shouldLearnTheNextMessage()
{
    Rig r;
    bindTracks(r, 2);
    r.cues.addCue(playCue(0));
    const int i = r.ext.addMidiBinding(binding(QStringLiteral("note"), 0, QStringLiteral("go")));
    QSignalSpy learned(&r.ext, &ExternalControl::learningChanged);
    QVERIFY(r.ext.learnMidi(i));
    QCOMPARE(r.ext.learning(), i);

    // Aprender no ejecuta la acción; soltar una nota no cuenta.
    QVERIFY(!r.ext.handleMidi(MidiInput::NoteOff, 3, 40, 0));
    QCOMPARE(r.ext.learning(), i);
    QVERIFY(r.ext.handleMidi(MidiInput::ControlChange, 3, 64, 127));
    QCOMPARE(r.ext.learning(), -1);
    QCOMPARE(r.cues.standby(), 0);
    const QVariantMap b = r.ext.midiBindings().at(i).toMap();
    QCOMPARE(b.value(QStringLiteral("kind")).toString(), QStringLiteral("cc"));
    QCOMPARE(b.value(QStringLiteral("channel")).toInt(), 3);
    QCOMPARE(b.value(QStringLiteral("number")).toInt(), 64);
    QCOMPARE(learned.count(), 2);

    // Ahora dispara (tras soltar y volver a pulsar).
    r.ext.handleMidi(MidiInput::ControlChange, 3, 64, 0);
    QVERIFY(r.ext.handleMidi(MidiInput::ControlChange, 3, 64, 127));
    QCOMPARE(r.cues.standby(), 1);

    QVERIFY(r.ext.removeMidiBinding(i));
    QVERIFY(r.ext.midiBindings().isEmpty());
    QVERIFY(!r.ext.learnMidi(0));
}

void TstExternal::midi_targetZero_shouldUseSelectedChannel()
{
    Rig r;
    bindTracks(r, 3);
    r.ext.addMidiBinding(binding(QStringLiteral("note"), 36, QStringLiteral("togglePlay"), 0));
    QVERIFY(!r.ext.handleMidi(MidiInput::NoteOn, 1, 36, 90)); // sin canal seleccionado
    QVERIFY(r.cmd.selectChannel(1));
    QVERIFY(r.ext.handleMidi(MidiInput::NoteOn, 1, 36, 90));
    QTRY_VERIFY(r.ch(1)->isPlaying());
    QVERIFY(!r.ch(0)->isPlaying());
}

void TstExternal::settings_shouldPersist()
{
    const QString path = m_dir.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(path, QSettings::IniFormat);
        Rig r;
        ExternalControl ext(&r.cmd, &r.engine, &r.presets, &r.cues, &settings);
        ext.setOscPort(9123);
        ext.setFeedbackEnabled(true);
        ext.setFeedbackHost(QStringLiteral(" 192.168.1.20 "));
        ext.setFeedbackPort(9124);
        ext.setMidiSource(QStringLiteral("nanoKONTROL2: nanoKONTROL2 _ CTRL"));
        ext.addMidiBinding(binding(QStringLiteral("cc"), 41, QStringLiteral("go"), 1, 1));
        ext.addMidiBinding(binding(QStringLiteral("cc"), 0, QStringLiteral("volume"), 4));
    }
    QSettings settings(path, QSettings::IniFormat);
    Rig r;
    ExternalControl ext(&r.cmd, &r.engine, &r.presets, &r.cues, &settings);
    QCOMPARE(ext.oscPort(), 9123);
    QVERIFY(ext.feedbackEnabled());
    QCOMPARE(ext.feedbackHost(), QStringLiteral("192.168.1.20"));
    QCOMPARE(ext.feedbackPort(), 9124);
    QCOMPARE(ext.midiSource(), QStringLiteral("nanoKONTROL2: nanoKONTROL2 _ CTRL"));
    QCOMPARE(ext.midiBindings().size(), 2);
    const QVariantMap second = ext.midiBindings().at(1).toMap();
    QCOMPARE(second.value(QStringLiteral("action")).toString(), QStringLiteral("volume"));
    QCOMPARE(second.value(QStringLiteral("target")).toInt(), 4);
    QVERIFY(!ext.describeTrigger(second).isEmpty());
    QVERIFY(!ext.actions().isEmpty());
}

void TstExternal::midiInput_shouldFailGracefully_withoutSequencer()
{
    MidiInput midi;
    if (!QFile::exists(QStringLiteral("/dev/snd/seq")) || !MidiInput::supported()) {
        QVERIFY(!midi.open());
        QVERIFY(!midi.error().isEmpty());
        QVERIFY(!midi.isOpen());
        QVERIFY(midi.sources().isEmpty());
        midi.setSource(QStringLiteral("whatever"));
        midi.refresh();
        midi.close();
        return;
    }
    QVERIFY(midi.open());
    QVERIFY(midi.isOpen());
    midi.refresh();
    midi.close();
    QVERIFY(!midi.isOpen());
}

QTEST_GUILESS_MAIN(TstExternal)
#include "tst_external.moc"
