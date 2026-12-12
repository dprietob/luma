// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Capa de comandos (fase 3). Criterio de salida: toda acción de la interfaz
// pasa por ControlCommands. Se comprueba de dos formas, sin cargar QML:
//  1. Ningún archivo .qml modifica directamente los objetos del motor.
//  2. Cada acción de la interfaz actual se reproduce con ControlCommands y
//     produce el efecto esperado; las de edición se deshacen y rehacen.

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "TrackTimeline.h"
#include "UndoManager.h"
#include "control/ControlCommands.h"
#include "cues/CueList.h"
#include "dsp/Decibels.h"
#include "flows/FlowManager.h"

#include "MockAudioBackend.h"

#include <QDirIterator>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TstCommands : public QObject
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
        AudioChannel* ch(int i) { return engine.channelAt(i); }
    };

private slots:
    void qml_shouldNotMutateEngineDirectly();
    void transportAndLevels_shouldReachChannels();
    void muteSoloPfl_shouldReachChannels();
    void channelEdits_shouldUndoAndRedo();
    void effectsAndRegion_shouldUndo_andMergeDrags();
    void trackBinding_shouldUndo();
    void presetsCuesFlows_shouldUndo();
    void liveMixing_shouldNotEnterHistory();
    void execute_shouldDispatchByName();
    void invalidArguments_shouldBeRejected();
    void showMode_everyCommandShouldBeClassified();
    void showMode_shouldBlockEditing_andAllowLive();
    void goGuard_shouldIgnoreDoubleGo();
};

void TstCommands::qml_shouldNotMutateEngineDirectly()
{
    // Llamadas de solo lectura permitidas sobre los singletons del motor.
    const QStringList readOnly { QStringLiteral("channelAt"), QStringLiteral("channelOrder"),
                                 QStringLiteral("bindingsFor"), QStringLiteral("flowData"),
                                 QStringLiteral("presetName"), QStringLiteral("presetColor"),
                                 QStringLiteral("presetDirty"), QStringLiteral("cueData"),
                                 QStringLiteral("normalizeOf"), QStringLiteral("tagsOf"),
                                 QStringLiteral("channelInfo"), QStringLiteral("allTags"),
                                 // Lectura de filas del modelo (biblioteca ordenada y filtrada).
                                 QStringLiteral("index"), QStringLiteral("data"),
                                 // Mantenimiento de la caché (Preferencias), no es de la mezcla.
                                 QStringLiteral("warmTrackCache") };
    const QRegularExpression call(QStringLiteral(
        R"(\b(AudioEngine|MasterBus|PresetManager|FlowManager|TrackLibrary|CueList)\.(\w+)\s*\()"));
    const QRegularExpression assign(QStringLiteral(
        R"(\b(AudioEngine|MasterBus|PresetManager|FlowManager|TrackLibrary|CueList)\.\w+\s*=[^=])"));
    const QRegularExpression objectMutation(QStringLiteral(
        R"((\bchannel|\beffects|\btimeline|\btl)\.(\w+\s*=[^=]|(play|pause|stop|fadeIn|fadeOut|cancelFade|fadeTo|setVolume|setPan|setStart|setEnd|clearStart|clearEnd|reset\w*|setEqBandGain|bindTrack|unbindTrack|resetClip)\s*\())"));

    QStringList offenders;
    int files = 0;
    QDirIterator it(QStringLiteral(QML_SOURCE_DIR), { QStringLiteral("*.qml") }, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        ++files;
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        int lineNo = 0;
        for (const QString& line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
            ++lineNo;
            const QString code = line.section(QStringLiteral("//"), 0, 0);
            // Edición del borrador de un nodo de flow (no es la mezcla; se guarda con updateFlow).
            if (line.contains(QStringLiteral("borrador del nodo de flow"))) continue;
            bool bad = assign.match(code).hasMatch() || objectMutation.match(code).hasMatch();
            auto calls = call.globalMatch(code);
            while (calls.hasNext()) bad = bad || !readOnly.contains(calls.next().captured(2));
            if (bad)
                offenders << QStringLiteral("%1:%2: %3").arg(path).arg(lineNo).arg(line.trimmed());
        }
    }
    QVERIFY(files > 30);
    QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QLatin1Char('\n'))));
}

void TstCommands::transportAndLevels_shouldReachChannels()
{
    Rig r;
    QVERIFY(r.cmd.bindTrack(0, makeFile(QStringLiteral("a.wav"))));
    QTRY_VERIFY(r.ch(0)->isReady());
    QSignalSpy executed(&r.cmd, &ControlCommands::commandExecuted);

    QVERIFY(r.cmd.togglePlay(0));
    QVERIFY(r.ch(0)->isPlaying());
    QVERIFY(r.cmd.togglePlay(0));
    QVERIFY(r.ch(0)->isPaused());
    QVERIFY(r.cmd.play(0));
    QVERIFY(r.cmd.stop(0));
    QVERIFY(!r.ch(0)->isPlaying());

    QVERIFY(r.cmd.setVolume(0, 0.5));
    QCOMPARE(r.ch(0)->volume(), 0.5f);
    QVERIFY(r.cmd.setVolumeDb(0, -12.0));
    QVERIFY(qAbs(r.ch(0)->volumeDb() - (-12.0f)) < 1e-3f);
    QVERIFY(r.cmd.nudgeVolumeDb(0, 3.0));
    QVERIFY(qAbs(r.ch(0)->volumeDb() - (-9.0f)) < 1e-3f);
    QVERIFY(r.cmd.setPan(0, -0.25));
    QCOMPARE(r.ch(0)->pan(), -0.25f);
    QVERIFY(r.cmd.setMasterVolumeDb(-6.0));
    QVERIFY(qAbs(r.master.channelMasterVolumeDb() - (-6.0f)) < 1e-3f);

    r.backend.rampTimeScale = 0.01;
    QVERIFY(r.cmd.play(0));
    QVERIFY(r.cmd.fade(0, -20.0, 1.0));
    QTRY_VERIFY(qAbs(r.ch(0)->volumeDb() - (-20.0f)) < 0.01f);
    QVERIFY(r.cmd.fadeOut(0));
    QVERIFY(r.cmd.cancelFade(0));
    QVERIFY(r.cmd.panic());
    QCOMPARE(r.backend.panicCount, 1);

    QCOMPARE(executed.count(), 14);
    QCOMPARE(executed.first().first().toString(), QStringLiteral("togglePlay"));
}

void TstCommands::muteSoloPfl_shouldReachChannels()
{
    Rig r;
    QVERIFY(r.cmd.toggleMute(1));
    QVERIFY(r.ch(1)->muted());
    QVERIFY(r.cmd.solo(2, true));
    QVERIFY(!r.ch(0)->audible());
    QVERIFY(r.ch(2)->audible());
    QVERIFY(r.cmd.clearSolo());
    QVERIFY(r.ch(0)->audible());
    QVERIFY(r.cmd.togglePfl(3));
    QVERIFY(r.ch(3)->pfl());
    r.ch(3)->updateVuLevel(1.5f, 0.0f);
    QVERIFY(r.ch(3)->clipped());
    QVERIFY(r.cmd.resetClip(3));
    QVERIFY(!r.ch(3)->clipped());
    QVERIFY(r.cmd.selectChannel(3));
    QCOMPARE(r.cmd.selectedChannel(), 3);
    // La mezcla en directo no entra en el historial.
    QCOMPARE(r.undo.count(), 0);
}

void TstCommands::channelEdits_shouldUndoAndRedo()
{
    Rig r;
    const QString oldName = r.ch(0)->name();
    QVERIFY(r.cmd.setChannelName(0, QStringLiteral("Lluvia")));
    QVERIFY(r.cmd.setChannelColor(0, QColor(Qt::red)));
    QVERIFY(r.cmd.setLoop(0, true));
    QVERIFY(r.cmd.setAux(0, true));
    QVERIFY(r.cmd.setFadeMode(0, 3));
    QCOMPARE(r.undo.count(), 5);

    QVERIFY(r.cmd.undo());
    QCOMPARE(r.ch(0)->fadeMode(), 0);
    QVERIFY(r.cmd.undo());
    QVERIFY(!r.ch(0)->aux());
    QVERIFY(r.cmd.undo());
    QVERIFY(r.cmd.undo());
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.ch(0)->name(), oldName);
    QVERIFY(!r.cmd.undo());

    QVERIFY(r.cmd.redo());
    QCOMPARE(r.ch(0)->name(), QStringLiteral("Lluvia"));
    QVERIFY(r.cmd.redo());
    QCOMPARE(r.ch(0)->color(), QColor(Qt::red));
    QCOMPARE(r.undo.undoText(), QStringLiteral("Channel color"));
}

void TstCommands::effectsAndRegion_shouldUndo_andMergeDrags()
{
    Rig r;
    // Arrastrar un mando: muchas órdenes seguidas, una sola entrada.
    for (int i = 1; i <= 20; ++i)
        QVERIFY(r.cmd.setEffect(0, QStringLiteral("reverbMix"), i / 20.0));
    QCOMPARE(r.undo.count(), 1);
    QCOMPARE(r.ch(0)->effects()->property("reverbMix").toFloat(), 1.0f);
    QVERIFY(r.cmd.setEqBand(0, 2, 4.5));
    QVERIFY(r.cmd.resetEffect(0, QStringLiteral("eq")));
    QCOMPARE(r.undo.count(), 3);

    QVERIFY(r.cmd.undo()); // vuelve la banda a +4,5
    QCOMPARE(r.ch(0)->effects()->eqBands().at(2).toFloat(), 4.5f);
    QVERIFY(r.cmd.undo());
    QVERIFY(r.cmd.undo()); // mezcla de reverb a su valor de antes de arrastrar
    QCOMPARE(r.ch(0)->effects()->property("reverbMix").toFloat(),
             ChannelEffects(nullptr).property("reverbMix").toFloat());

    QVERIFY(r.cmd.setRegionStart(0, 0.25));
    QVERIFY(r.cmd.setRegionEnd(0, 0.75));
    QVERIFY(r.ch(0)->timeline()->hasStart());
    QVERIFY(r.cmd.undo());
    QVERIFY(!r.ch(0)->timeline()->hasEnd());
    QVERIFY(r.cmd.undo());
    QVERIFY(!r.ch(0)->timeline()->hasStart());
    QVERIFY(!r.cmd.setEffect(0, QStringLiteral("noSuchProperty"), 1));
}

void TstCommands::trackBinding_shouldUndo()
{
    Rig r;
    const QString a = makeFile(QStringLiteral("t1.wav"));
    const QString b = makeFile(QStringLiteral("t2.wav"));
    QVERIFY(r.cmd.bindTrack(0, a));
    QVERIFY(r.cmd.bindTrack(0, b));
    QVERIFY(r.cmd.unbindChannel(0));
    QVERIFY(r.ch(0)->filePath().isEmpty());
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.ch(0)->filePath(), b);
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.ch(0)->filePath(), a);
    QVERIFY(r.cmd.undo());
    QVERIFY(r.ch(0)->filePath().isEmpty());
    QVERIFY(r.cmd.redo());
    QCOMPARE(r.ch(0)->filePath(), a);

    QVariantList order;
    for (int i = r.engine.channelCount() - 1; i >= 0; --i) order.append(i);
    QVERIFY(!r.cmd.setChannelOrder({ 2, 1, 0 })); // incompleta: se rechaza
    QVERIFY(r.cmd.setChannelOrder(order));
    QCOMPARE(r.engine.channelOrder().first().toInt(), r.engine.channelCount() - 1);
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.engine.channelOrder().first().toInt(), 0);
}

void TstCommands::presetsCuesFlows_shouldUndo()
{
    Rig r;
    QVERIFY(r.cmd.renamePreset(2, QStringLiteral("Tormenta")));
    QVERIFY(r.cmd.setPresetColor(2, QColor(Qt::blue)));
    QCOMPARE(r.presets.presetName(2), QStringLiteral("Tormenta"));
    QVERIFY(r.cmd.undo());
    QVERIFY(!r.presets.presetColor(2).isValid());
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.presets.presetName(2), PresetManager::defaultPresetName(2));

    const QString cue = r.cmd.addCue({ { QStringLiteral("name"), QStringLiteral("Entrada") } });
    QVERIFY(!cue.isEmpty());
    QVERIFY(r.cmd.updateCue(cue, { { QStringLiteral("preWait"), 2.5 } }));
    QCOMPARE(r.cues.cueAt(0).preWait, 2.5);
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.cues.cueAt(0).preWait, 0.0);
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.cues.count(), 0);
    QVERIFY(r.cmd.redo());
    QCOMPARE(r.cues.count(), 1);

    const QString flow = r.cmd.createFlow();
    QVERIFY(r.cmd.renameFlow(flow, QStringLiteral("Noche")));
    QVERIFY(r.cmd.removeFlow(flow));
    QVERIFY(r.flows.flows().isEmpty());
    QVERIFY(r.cmd.undo());
    QCOMPARE(r.flows.flows().size(), 1);
    QCOMPARE(r.flows.flowData(flow).value(QStringLiteral("name")).toString(),
             QStringLiteral("Noche"));
}

void TstCommands::liveMixing_shouldNotEnterHistory()
{
    Rig r;
    QVERIFY(r.cmd.setChannelName(0, QStringLiteral("Viento")));
    QVERIFY(r.cmd.setVolume(0, 0.3)); // directo: no entra
    QVERIFY(r.cmd.mute(0, true));
    QVERIFY(r.cmd.undo());
    // Deshacer el nombre no mueve el fader ni quita el mute.
    QCOMPARE(r.ch(0)->volume(), 0.3f);
    QVERIFY(r.ch(0)->muted());
    QVERIFY(r.ch(0)->name() != QStringLiteral("Viento"));
}

void TstCommands::execute_shouldDispatchByName()
{
    Rig r;
    QVERIFY(r.cmd.execute(QStringLiteral("setVolumeDb"), { 1, -6.0 }));
    QVERIFY(qAbs(r.ch(1)->volumeDb() - (-6.0f)) < 1e-3f);
    QVERIFY(r.cmd.execute(QStringLiteral("toggleMute"), { QStringLiteral("2") })); // "2" → 2
    QVERIFY(r.ch(2)->muted());
    QVERIFY(r.cmd.execute(QStringLiteral("setChannelName"), { 0, QStringLiteral("Mar") }));
    QCOMPARE(r.ch(0)->name(), QStringLiteral("Mar"));
    QVERIFY(!r.cmd.execute(QStringLiteral("noSuchCommand")));
    QVERIFY(!r.cmd.execute(QStringLiteral("setVolumeDb"), { 1 })); // faltan argumentos
    QVERIFY(!r.cmd.execute(QStringLiteral("execute"), { QStringLiteral("panic") }));
}

void TstCommands::invalidArguments_shouldBeRejected()
{
    Rig r;
    QVERIFY(!r.cmd.play(-1));
    QVERIFY(!r.cmd.play(r.engine.channelCount())); // fuera del número de canales
    QVERIFY(!r.cmd.play(0));                       // sin pista
    QVERIFY(!r.cmd.selectPreset(PresetManager::k_PresetCount));
    QVERIFY(!r.cmd.setVolume(0, -1.0));
    QVERIFY(!r.cmd.setChannelColor(0, QColor()));
    QVERIFY(!r.cmd.resetEffect(0, QStringLiteral("chorus")));
    QVERIFY(!r.cmd.setEqBand(0, 99, 1.0));
    QVERIFY(!r.cmd.setChannelCount(0));
    QCOMPARE(r.undo.count(), 0);
}

// Acciones de directo: siguen funcionando en modo función. Cualquier acción
// nueva debe añadirse aquí o bloquearse con locked() en ControlCommands.cpp.
static const QStringList k_LiveCommands {
    QStringLiteral("play"),
    QStringLiteral("pause"),
    QStringLiteral("stop"),
    QStringLiteral("togglePlay"),
    QStringLiteral("fadeIn"),
    QStringLiteral("fadeOut"),
    QStringLiteral("cancelFade"),
    QStringLiteral("fade"),
    QStringLiteral("setPlayhead"),
    QStringLiteral("stopAll"),
    QStringLiteral("panic"),
    QStringLiteral("setVolume"),
    QStringLiteral("setVolumeDb"),
    QStringLiteral("nudgeVolumeDb"),
    QStringLiteral("setPan"),
    QStringLiteral("setMasterVolume"),
    QStringLiteral("setMasterVolumeDb"),
    QStringLiteral("mute"),
    QStringLiteral("toggleMute"),
    QStringLiteral("solo"),
    QStringLiteral("toggleSolo"),
    QStringLiteral("clearSolo"),
    QStringLiteral("pfl"),
    QStringLiteral("togglePfl"),
    QStringLiteral("resetClip"),
    QStringLiteral("selectChannel"),
    QStringLiteral("selectNextChannel"),
    QStringLiteral("selectPreviousChannel"),
    QStringLiteral("selectPreset"),
    QStringLiteral("go"),
    QStringLiteral("back"),
    QStringLiteral("cancelCues"),
    QStringLiteral("setCueStandby"),
    QStringLiteral("runFlow"),
    QStringLiteral("stopFlow"),
    QStringLiteral("previewTrack"),
    QStringLiteral("stopPreview"),
    QStringLiteral("setLoop"),
    QStringLiteral("setGridMode"),
    QStringLiteral("execute"),
};

void TstCommands::showMode_everyCommandShouldBeClassified()
{
    QFile file(QStringLiteral(COMMANDS_SOURCE));
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString source = QString::fromUtf8(file.readAll());
    const QMetaObject& mo = ControlCommands::staticMetaObject;
    QStringList unclassified;
    for (int i = mo.methodOffset(); i < mo.methodCount(); ++i) {
        const QMetaMethod m = mo.method(i);
        if (m.methodType() != QMetaMethod::Method || m.access() != QMetaMethod::Public) continue;
        const QString name = QString::fromLatin1(m.name());
        const bool guarded = source.contains(QStringLiteral("locked(\"%1\")").arg(name));
        const bool live = k_LiveCommands.contains(name);
        if (guarded == live) unclassified << name;
    }
    QVERIFY2(unclassified.isEmpty(), qPrintable(unclassified.join(QStringLiteral(", "))));
}

void TstCommands::showMode_shouldBlockEditing_andAllowLive()
{
    Rig r;
    QVERIFY(r.cmd.bindTrack(0, makeFile(QStringLiteral("s1.wav"))));
    QVERIFY(r.cmd.bindTrack(1, makeFile(QStringLiteral("s2.wav"))));
    QTRY_VERIFY(r.ch(1)->isReady());
    const QString cue1 = r.cmd.addCue(
        { { QStringLiteral("action"), CueList::ActionPlay }, { QStringLiteral("channel"), 0 } });
    r.cmd.addCue(
        { { QStringLiteral("action"), CueList::ActionPlay }, { QStringLiteral("channel"), 1 } });
    QVERIFY(r.cmd.setChannelName(0, QStringLiteral("Lluvia")));

    QSignalSpy changed(&r.cmd, &ControlCommands::showModeChanged);
    QSignalSpy rejected(&r.cmd, &ControlCommands::rejectedInShowMode);
    r.cmd.setShowMode(true);
    QVERIFY(r.cmd.showMode());
    QCOMPARE(changed.count(), 1);

    // Edición: rechazada y sin cambios.
    QVERIFY(!r.cmd.setChannelName(0, QStringLiteral("Otro")));
    QCOMPARE(r.ch(0)->name(), QStringLiteral("Lluvia"));
    QVERIFY(r.cmd.addCue({ { QStringLiteral("action"), CueList::ActionStopAll } }).isEmpty());
    QVERIFY(!r.cmd.removeCue(cue1));
    QVERIFY(!r.cmd.moveCue(0, 1));
    QCOMPARE(r.cues.count(), 2);
    QVERIFY(!r.cmd.renamePreset(0, QStringLiteral("X")));
    QVERIFY(!r.cmd.bindTrack(2, makeFile(QStringLiteral("s3.wav"))));
    QVERIFY(r.ch(2)->filePath().isEmpty());
    QVERIFY(!r.cmd.setEqBand(0, 0, 6.0));
    QVERIFY(!r.cmd.setRegionStart(0, 0.2));
    QVERIFY(r.cmd.createFlow().isEmpty());
    QVERIFY(!r.cmd.setChannelCount(4));
    QVERIFY(r.undo.canUndo());
    QVERIFY(!r.cmd.undo()); // deshacer también edita
    QCOMPARE(r.ch(0)->name(), QStringLiteral("Lluvia"));
    // Por nombre (OSC, mesa) igual.
    QVERIFY(!r.cmd.execute(QStringLiteral("setChannelName"), { 0, QStringLiteral("Y") }));
    QVERIFY(rejected.count() >= 11);
    QCOMPARE(rejected.constFirst().at(0).toString(), QStringLiteral("setChannelName"));

    // Directo: funciona.
    QVERIFY(r.cmd.go());
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(r.cmd.setVolumeDb(0, -6.0));
    QVERIFY(r.cmd.toggleMute(1));
    QVERIFY(r.cmd.setCueStandby(0));
    QVERIFY(r.cmd.selectPreset(1));
    QVERIFY(r.cmd.selectChannel(0));
    QVERIFY(r.cmd.stopAll());
    QVERIFY(r.cmd.panic());

    // Al salir, se puede editar de nuevo.
    r.cmd.setShowMode(false);
    QCOMPARE(changed.count(), 2);
    QVERIFY(r.cmd.setChannelName(0, QStringLiteral("Otro")));
}

void TstCommands::goGuard_shouldIgnoreDoubleGo()
{
    Rig r;
    for (int i = 0; i < 3; ++i)
        r.cmd.addCue({ { QStringLiteral("action"), CueList::ActionStopAll } });
    QSignalSpy ignored(&r.cmd, &ControlCommands::goIgnored);

    r.cmd.setGoGuardMs(300);
    QVERIFY(r.cmd.go());
    QVERIFY(!r.cmd.go());                          // doble pulsación
    QVERIFY(!r.cmd.execute(QStringLiteral("go"))); // también por nombre (OSC, mesa)
    QCOMPARE(ignored.count(), 2);
    QCOMPARE(r.cues.standby(), 1);
    QTest::qWait(330);
    QVERIFY(r.cmd.go());
    QCOMPARE(r.cues.standby(), 2);

    r.cmd.setGoGuardMs(0); // sin protección
    QVERIFY(r.cmd.back());
    QVERIFY(r.cmd.go());
    QVERIFY(r.cmd.back());
    QVERIFY(r.cmd.go());
    QCOMPARE(r.cues.standby(), 2);
}

QTEST_GUILESS_MAIN(TstCommands)
#include "tst_commands.moc"
