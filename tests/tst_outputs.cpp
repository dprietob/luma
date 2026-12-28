// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Salidas (fase 8): buses MAIN, AUX y OUT 3…8 en pares de canales, sistema de
// audio y bloque, y su paso por el proyecto (con proyectos antiguos).

#include "AudioChannel.h"
#include "AudioDeviceManager.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "control/ControlCommands.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"
#include "UndoManager.h"

#include "MockAudioBackend.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>

class TstOutputs : public QObject
{
    Q_OBJECT

private:
    static void addDevices(MockAudioBackend& backend)
    {
        backend.devices = {
            { 0, QStringLiteral("Focusrite 18i8 — ALSA"), 8, QStringLiteral("ALSA") },
            { 1, QStringLiteral("Auriculares — ALSA"), 2, QStringLiteral("ALSA") }
        };
    }

private slots:
    void defaults_shouldMatchLuma1();
    void destinations_shouldFollowDeviceChannels();
    void routing_shouldReachBackend_andKeepMainOn();
    void json_shouldRoundTrip_andMigrateOldProjects();
    void systemAndBlock_shouldReachBackend();
    void channelOutput_shouldPersist_andReadOldAux();
    void setOutput_shouldUndo_andBeLockedInShowMode();
};

void TstOutputs::defaults_shouldMatchLuma1()
{
    MockAudioBackend backend;
    AudioDeviceManager devices(&backend);
    QCOMPARE(devices.outputNames().size(), AudioDeviceManager::k_BusCount);
    QCOMPARE(devices.outputNames().at(0), QStringLiteral("MAIN"));
    QCOMPARE(devices.outputNames().at(1), QStringLiteral("AUX"));
    QCOMPARE(devices.outputNames().at(2), QStringLiteral("OUT 3"));
    QCOMPARE(backend.lastRouting.size(), AudioDeviceManager::k_BusCount);
    QCOMPARE(backend.lastRouting.at(0), (OutputRoute { 0, 0 }));
    QCOMPARE(backend.lastRouting.at(1), (OutputRoute { 1, 0 }));
    QCOMPARE(backend.lastRouting.at(2).route, -1);
    // Sin segundo dispositivo, AUX no tiene destino (suena por MAIN).
    QVERIFY(!devices.outputs().at(1).toMap().value(QStringLiteral("live")).toBool());
    QVERIFY(devices.outputs().at(0).toMap().value(QStringLiteral("live")).toBool());
}

void TstOutputs::destinations_shouldFollowDeviceChannels()
{
    MockAudioBackend backend;
    addDevices(backend);
    AudioDeviceManager devices(&backend);
    devices.reloadList();
    // Por defecto (sin elegir dispositivo): apagado + 1-2.
    QCOMPARE(devices.destinations().size(), 2);

    devices.setMainOutput(QStringLiteral("Focusrite 18i8 — ALSA"));
    QCOMPARE(devices.destinations().size(), 1 + 4); // apagado + 4 pares
    devices.setAuxOutput(QStringLiteral("Auriculares — ALSA"));
    QCOMPARE(devices.destinations().size(), 1 + 4 + 1);
    QVERIFY(devices.outputs().at(1).toMap().value(QStringLiteral("live")).toBool());

    // Un par que el dispositivo no tiene queda sin destino.
    devices.setOutputDestination(2, 1, 3);
    QVERIFY(!devices.outputs().at(2).toMap().value(QStringLiteral("live")).toBool());
    devices.setOutputDestination(2, 0, 3);
    QVERIFY(devices.outputs().at(2).toMap().value(QStringLiteral("live")).toBool());
    QCOMPARE(devices.outputs().at(2).toMap().value(QStringLiteral("destination")).toString(),
             QStringLiteral("Main device · 7-8"));
}

void TstOutputs::routing_shouldReachBackend_andKeepMainOn()
{
    MockAudioBackend backend;
    AudioDeviceManager devices(&backend);
    QSignalSpy changed(&devices, &AudioDeviceManager::outputsChanged);
    devices.setOutputDestination(3, 0, 2);
    QCOMPARE(backend.lastRouting.at(3), (OutputRoute { 0, 2 }));
    QCOMPARE(changed.size(), 1);
    devices.setOutputDestination(3, 0, 2); // sin cambios: no avisa
    QCOMPARE(changed.size(), 1);

    devices.setOutputDestination(0, -1, 0); // MAIN no se apaga
    QCOMPARE(backend.lastRouting.at(0).route, 0);
    devices.setOutputDestination(0, 1, 0); // ni se va al segundo dispositivo
    QCOMPARE(backend.lastRouting.at(0).route, 0);
    devices.setOutputDestination(0, 0, 1); // pero sí cambia de par
    QCOMPARE(backend.lastRouting.at(0), (OutputRoute { 0, 1 }));

    devices.setOutputName(3, QStringLiteral("  In-ear batería  "));
    QCOMPARE(devices.outputNames().at(3), QStringLiteral("In-ear batería"));
    devices.setOutputName(3, QString()); // vacío: vuelve al nombre por defecto
    QCOMPARE(devices.outputNames().at(3), QStringLiteral("OUT 4"));
}

void TstOutputs::json_shouldRoundTrip_andMigrateOldProjects()
{
    MockAudioBackend backend;
    addDevices(backend);
    AudioDeviceManager devices(&backend);
    devices.reloadList();
    devices.setMainOutput(QStringLiteral("Focusrite 18i8 — ALSA"));
    devices.setOutputDestination(2, 0, 1);
    devices.setOutputName(2, QStringLiteral("Sala"));
    devices.setOutputDestination(1, -1, 0);
    const QJsonObject json = devices.toJson();

    MockAudioBackend backend2;
    addDevices(backend2);
    AudioDeviceManager other(&backend2);
    other.applyJson(json);
    QCOMPARE(other.mainOutput(), QStringLiteral("Focusrite 18i8 — ALSA"));
    QCOMPARE(other.outputNames().at(2), QStringLiteral("Sala"));
    QCOMPARE(backend2.lastRouting.at(2), (OutputRoute { 0, 1 }));
    QCOMPARE(backend2.lastRouting.at(1).route, -1);

    // Proyecto de Luma 1.x: solo main y aux → salidas por defecto.
    other.applyJson(
        QJsonObject { { QStringLiteral("main"), QString() },
                      { QStringLiteral("aux"), QStringLiteral("Auriculares — ALSA") } });
    QCOMPARE(other.auxOutput(), QStringLiteral("Auriculares — ALSA"));
    QCOMPARE(other.outputNames().at(2), QStringLiteral("OUT 3"));
    QCOMPARE(backend2.lastRouting.at(1), (OutputRoute { 1, 0 }));
    QCOMPARE(backend2.lastRouting.at(2).route, -1);
}

void TstOutputs::systemAndBlock_shouldReachBackend()
{
    MockAudioBackend backend;
    addDevices(backend);
    AudioDeviceManager devices(&backend);
    devices.reloadList();
    devices.setMainOutput(QStringLiteral("Focusrite 18i8 — ALSA"));
    QCOMPARE(devices.hostApis().size(), 2);

    QSignalSpy spy(&devices, &AudioDeviceManager::hostApiChanged);
    backend.devices = { { 5, QStringLiteral("system — JACK Audio Connection Kit"), 2,
                          QStringLiteral("JACK Audio Connection Kit") } };
    devices.setHostApi(QStringLiteral("JACK Audio Connection Kit"));
    QCOMPARE(backend.hostApi, QStringLiteral("JACK Audio Connection Kit"));
    QCOMPARE(spy.size(), 1);
    // El dispositivo de ALSA no existe en JACK: vuelve al de por defecto.
    QVERIFY(devices.mainOutput().isEmpty());

    devices.setBufferFrames(128);
    QCOMPARE(backend.bufferFrames, 128);
    devices.setBufferFrames(10); // por debajo del mínimo
    QCOMPARE(devices.bufferFrames(), 32);
    devices.setBufferFrames(-1); // automático
    QCOMPARE(backend.bufferFrames, 0);
}

void TstOutputs::channelOutput_shouldPersist_andReadOldAux()
{
    QCOMPARE(AudioChannel::outputFromJson(QJsonObject { { QStringLiteral("aux"), true } }), 1);
    QCOMPARE(AudioChannel::outputFromJson(QJsonObject { { QStringLiteral("aux"), false } }), 0);
    QCOMPARE(AudioChannel::outputFromJson(
                 QJsonObject { { QStringLiteral("aux"), false }, { QStringLiteral("output"), 4 } }),
             4);
    QCOMPARE(AudioChannel::outputFromJson(QJsonObject { { QStringLiteral("output"), 99 } }), 7);
    QCOMPARE(AudioChannel::outputFromJson(QJsonObject {}), 0);

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    engine.channelAt(0)->setOutput(3);
    QVERIFY(!engine.channelAt(0)->aux());
    engine.channelAt(1)->setAux(true);
    QCOMPARE(engine.channelAt(1)->output(), 1);

    const QJsonObject state = engine.channelAt(0)->captureState();
    QCOMPARE(state.value(QStringLiteral("output")).toInt(), 3);
    QCOMPARE(state.value(QStringLiteral("aux")).toBool(), false);
    engine.channelAt(2)->restoreState(state, false);
    QCOMPARE(engine.channelAt(2)->output(), 3);

    const QJsonObject root = presets.toJson();
    AudioEngine engine2(&backend, &master, &lib);
    PresetManager presets2(&engine2, &master);
    presets2.applyJson(root);
    QCOMPARE(engine2.channelAt(0)->output(), 3);
    QCOMPARE(engine2.channelAt(1)->output(), 1);
}

void TstOutputs::setOutput_shouldUndo_andBeLockedInShowMode()
{
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    FlowManager flows(&engine, &presets, &backend);
    CueList cues(&engine, &presets, &flows);
    UndoManager undo;
    ControlCommands cmd(&engine, &presets, &cues, &flows, &undo);

    QVERIFY(cmd.setOutput(0, 5));
    QCOMPARE(engine.channelAt(0)->output(), 5);
    QVERIFY(cmd.undo());
    QCOMPARE(engine.channelAt(0)->output(), 0);
    QVERIFY(cmd.redo());
    QCOMPARE(engine.channelAt(0)->output(), 5);

    cmd.setShowMode(true);
    QVERIFY(!cmd.setOutput(0, 2));
    QCOMPARE(engine.channelAt(0)->output(), 5);
}

QTEST_GUILESS_MAIN(TstOutputs)
#include "tst_outputs.moc"
