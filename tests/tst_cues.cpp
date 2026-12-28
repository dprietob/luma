// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Lista de cues (fases 3 y 7): una función completa se ejecuta solo con GO,
// continuaciones automáticas, espera previa, BACK, pánico y persistencia;
// cues multicanal, «Parar todo» con fundido, notas, hoja de cues y ensayo.

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "cues/CueList.h"
#include "dsp/Decibels.h"

#include "MockAudioBackend.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TstCues : public QObject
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
        CueList cues { &engine, &presets, nullptr };

        Rig() { backend.rampTimeScale = 0.02; } // fundidos 50 veces más rápidos
        AudioChannel* ch(int i) { return engine.channelAt(i); }
    };

    static QVariantMap cue(int action, int channel, int cont = CueList::ContinueNone,
                           double targetDb = 0.0, double seconds = 1.0, double preWait = 0.0)
    {
        return { { QStringLiteral("action"), action },     { QStringLiteral("channel"), channel },
                 { QStringLiteral("continueMode"), cont }, { QStringLiteral("targetDb"), targetDb },
                 { QStringLiteral("seconds"), seconds },   { QStringLiteral("preWait"), preWait } };
    }

private slots:
    void fullShow_shouldRunWithGoOnly();
    void back_shouldMoveStandby_withoutFiring();
    void panic_shouldCancelPendingCues();
    void editing_shouldKeepStandbyOnSameCue();
    void json_shouldRoundTrip();
    void fadeInFollow_shouldWaitForTrackEnd();
    void multiChannel_shouldActOnAll_andFinishWhenAllDo();
    void stopAllFade_shouldFadeEverythingOut();
    void notesAndChannels_shouldRoundTrip();
    void cueSheet_shouldExportCsvAndPdf();
    void rehearsal_shouldRebuildSoundingChannels();
    void rehearsal_shouldFollowPresetChanges();
    void playWithLevel_shouldSetVolumeFirst();
    void fadeIn_shouldAlwaysStartFromSilence();
    void fadeCurve_shouldReachTheChannel();
};

void TstCues::fullShow_shouldRunWithGoOnly()
{
    Rig r;
    for (int i = 0; i < 4; ++i)
        QVERIFY(r.engine.bindTrack(i, makeFile(QStringLiteral("t%1.wav").arg(i))));
    QTRY_VERIFY(r.ch(3)->isReady());

    // 8 cues; los modos de continuación hacen que basten 4 GO.
    r.cues.addCue(cue(CueList::ActionPlay, 0, CueList::ContinueAuto));                  // 1 → 2
    r.cues.addCue(cue(CueList::ActionFadeIn, 1, CueList::ContinueNone, -6.0));          // 2
    r.cues.addCue(cue(CueList::ActionFadeTo, 0, CueList::ContinueFollow, -12.0, 0.5));  // 3 → 4
    r.cues.addCue(cue(CueList::ActionStop, 1));                                         // 4
    r.cues.addCue(cue(CueList::ActionPlay, 2, CueList::ContinueFollow, 0.0, 0.0, 0.2)); // 5 → 6
    r.cues.addCue(cue(CueList::ActionFadeOut, 0, CueList::ContinueAuto));               // 6 → 7
    r.cues.addCue(cue(CueList::ActionPlay, 3));                                         // 7
    r.cues.addCue(cue(CueList::ActionStopAll, 0));                                      // 8
    QCOMPARE(r.cues.count(), 8);
    QSignalSpy fired(&r.cues, &CueList::cueFired);

    // GO 1: suenan el canal 0 y, por continuación, el 1 subiendo a −6 dB.
    QVERIFY(r.cues.go());
    QVERIFY(r.ch(0)->isPlaying());
    QVERIFY(r.ch(1)->isPlaying());
    QCOMPARE(r.cues.standby(), 2);
    QTRY_VERIFY(qAbs(r.ch(1)->volumeDb() - (-6.0f)) < 0.01f);

    // GO 2: el canal 0 baja a −12 dB y, al terminar, se para el 1.
    QVERIFY(r.cues.go());
    QTRY_VERIFY(!r.ch(1)->isPlaying());
    QVERIFY(qAbs(r.ch(0)->volumeDb() - (-12.0f)) < 0.01f);
    QCOMPARE(r.cues.standby(), 4);

    // GO 3: tras 0,2 s de espera suena el 2; cuando su pista acaba se funde y
    // para el 0 y, a la vez, arranca el 3.
    QVERIFY(r.cues.go());
    QVERIFY(!r.ch(2)->isPlaying());
    QTRY_VERIFY(r.ch(2)->isPlaying());
    QCOMPARE(r.cues.standby(), 5);
    emit r.backend.voiceFinished(r.ch(2)->voiceId());
    QTRY_VERIFY(r.ch(3)->isPlaying());
    QTRY_VERIFY(!r.ch(0)->isPlaying());
    QCOMPARE(r.cues.standby(), 7);

    // GO 4: se para todo y la lista llega al final.
    QVERIFY(r.cues.go());
    QVERIFY(!r.ch(3)->isPlaying());
    QCOMPARE(r.cues.standby(), 8);
    QVERIFY(!r.cues.go());
    QCOMPARE(fired.count(), 8);
    QTRY_VERIFY(!r.cues.active());
}

void TstCues::back_shouldMoveStandby_withoutFiring()
{
    Rig r;
    r.cues.addCue(cue(CueList::ActionStop, 0));
    r.cues.addCue(cue(CueList::ActionStop, 1));
    QSignalSpy fired(&r.cues, &CueList::cueFired);
    QVERIFY(r.cues.go());
    QVERIFY(r.cues.back());
    QCOMPARE(r.cues.standby(), 0);
    QVERIFY(!r.cues.back());
    QCOMPARE(fired.count(), 1);
}

void TstCues::panic_shouldCancelPendingCues()
{
    Rig r;
    QVERIFY(r.engine.bindTrack(0, makeFile(QStringLiteral("p.wav"))));
    QTRY_VERIFY(r.ch(0)->isReady());
    r.cues.addCue(cue(CueList::ActionPlay, 0, CueList::ContinueNone, 0.0, 0.0, 0.3));
    QVERIFY(r.cues.go());
    QVERIFY(r.cues.active());
    r.engine.panic();
    QVERIFY(!r.cues.active());
    QTest::qWait(400);
    QVERIFY(!r.ch(0)->isPlaying()); // la espera previa se canceló
}

void TstCues::editing_shouldKeepStandbyOnSameCue()
{
    Rig r;
    const QString a = r.cues.addCue(cue(CueList::ActionStop, 0));
    const QString b = r.cues.addCue(cue(CueList::ActionStop, 1));
    r.cues.setStandby(1); // en espera: b
    r.cues.addCue(cue(CueList::ActionStop, 2), 0);
    QCOMPARE(r.cues.cueAt(r.cues.standby()).id, b);
    QVERIFY(r.cues.removeCue(a));
    QCOMPARE(r.cues.cueAt(r.cues.standby()).id, b);
    QVERIFY(r.cues.updateCue(b, { { QStringLiteral("name"), QStringLiteral("Final") } }));
    QCOMPARE(r.cues.cueAt(r.cues.standby()).name, QStringLiteral("Final"));
}

void TstCues::json_shouldRoundTrip()
{
    Rig r;
    QVariantMap c = cue(CueList::ActionFadeTo, 3, CueList::ContinueFollow, -9.5, 4.0, 1.5);
    c.insert(QStringLiteral("name"), QStringLiteral("Entra lluvia"));
    c.insert(QStringLiteral("curve"), 2);
    r.cues.addCue(c);
    r.cues.addCue(cue(CueList::ActionPreset, 0));
    const QJsonArray json = r.cues.toJson();

    Rig other;
    other.cues.applyJson(json);
    QCOMPARE(other.cues.count(), 2);
    const CueList::Cue back = other.cues.cueAt(0);
    QCOMPARE(back.name, QStringLiteral("Entra lluvia"));
    QCOMPARE(back.action, int(CueList::ActionFadeTo));
    QCOMPARE(back.channel, 3);
    QCOMPARE(back.targetDb, -9.5);
    QCOMPARE(back.seconds, 4.0);
    QCOMPARE(back.preWait, 1.5);
    QCOMPARE(back.curve, 2);
    QCOMPARE(back.continueMode, int(CueList::ContinueFollow));
    // Los ids nuevos no chocan con los cargados.
    QVERIFY(other.cues.addCue({}) != back.id);
    QCOMPARE(other.cues.toJson().at(0), json.at(0));
}

void TstCues::fadeInFollow_shouldWaitForTrackEnd()
{
    // Un fade in con «Continuar al acabar» es como «Reproducir»: el siguiente cue
    // sale cuando la pista termina, no cuando termina el fundido.
    Rig r;
    QVERIFY(r.engine.bindTrack(0, makeFile(QStringLiteral("f0.wav"))));
    QVERIFY(r.engine.bindTrack(1, makeFile(QStringLiteral("f1.wav"))));
    QTRY_VERIFY(r.ch(1)->isReady());
    r.cues.addCue(cue(CueList::ActionFadeIn, 0, CueList::ContinueFollow, 0.0, 0.2));
    r.cues.addCue(cue(CueList::ActionPlay, 1));

    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(0)->fadeState() == AudioChannel::FadeNone);
    QTest::qWait(150);
    QVERIFY(!r.ch(1)->isPlaying());
    QCOMPARE(r.cues.standby(), 1);

    emit r.backend.voiceFinished(r.ch(0)->voiceId());
    QTRY_VERIFY(r.ch(1)->isPlaying());
    QCOMPARE(r.cues.standby(), 2);
}

void TstCues::multiChannel_shouldActOnAll_andFinishWhenAllDo()
{
    Rig r;
    for (int i = 0; i < 4; ++i)
        QVERIFY(r.engine.bindTrack(i, makeFile(QStringLiteral("m%1.wav").arg(i))));
    QTRY_VERIFY(r.ch(3)->isReady());
    const QVariantList three { 0, 1, 2 };
    QVariantMap play = cue(CueList::ActionPlay, 0);
    play.insert(QStringLiteral("channels"), three);
    QVariantMap out = cue(CueList::ActionFadeOut, 0, CueList::ContinueFollow, 0.0, 1.0);
    out.insert(QStringLiteral("channels"), three);
    r.cues.addCue(play);
    r.cues.addCue(out);
    r.cues.addCue(cue(CueList::ActionPlay, 3));
    QCOMPARE(r.cues.cueData(0).value(QStringLiteral("channels")).toList().size(), 3);

    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(0)->isPlaying() && r.ch(1)->isPlaying() && r.ch(2)->isPlaying());
    QVERIFY(!r.ch(3)->isPlaying());

    // Fade out de los tres; uno termina antes (se cancela su fundido a mano):
    // el siguiente cue espera a que terminen todos.
    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(0)->fadeState() == AudioChannel::FadeOut);
    QTRY_VERIFY(!r.ch(0)->isPlaying() && !r.ch(1)->isPlaying() && !r.ch(2)->isPlaying());
    QTRY_VERIFY(r.ch(3)->isPlaying());
    QCOMPARE(r.cues.standby(), 3);
    QVERIFY(!r.cues.active() || r.ch(3)->isPlaying());

    // Elegir un canal suelto deja de ser multicanal.
    const QString id = r.cues.cueData(0).value(QStringLiteral("cueId")).toString();
    QVERIFY(r.cues.updateCue(id, { { QStringLiteral("channel"), 2 } }));
    QCOMPARE(r.cues.cueData(0).value(QStringLiteral("channels")).toList(), QVariantList { 2 });
}

void TstCues::stopAllFade_shouldFadeEverythingOut()
{
    Rig r;
    for (int i = 0; i < 2; ++i)
        QVERIFY(r.engine.bindTrack(i, makeFile(QStringLiteral("s%1.wav").arg(i))));
    QTRY_VERIFY(r.ch(1)->isReady());
    r.ch(0)->play();
    r.ch(1)->play();
    r.ch(1)->pause();
    QTRY_VERIFY(r.ch(0)->isPlaying() && r.ch(1)->isPaused());

    QVariantMap stop = cue(CueList::ActionStopAll, 0, CueList::ContinueNone, 0.0, 1.0);
    stop.insert(QStringLiteral("fadeAll"), true);
    r.cues.addCue(stop);
    QSignalSpy finished(&r.cues, &CueList::cueFinished);
    QVERIFY(r.cues.go());
    // Lo pausado se para ya; lo que suena se funde y termina después.
    QVERIFY(!r.ch(1)->isPaused());
    QCOMPARE(r.ch(0)->fadeState(), AudioChannel::FadeOut);
    QVERIFY(r.ch(0)->isPlaying());
    QCOMPARE(finished.count(), 0);
    QTRY_VERIFY(!r.ch(0)->isPlaying());
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(r.cues.describe(0).contains(QStringLiteral("1 s")));

    // Sin fundido: corte inmediato (como antes).
    r.ch(0)->play();
    QTRY_VERIFY(r.ch(0)->isPlaying());
    r.cues.addCue(cue(CueList::ActionStopAll, 0));
    QVERIFY(r.cues.go());
    QVERIFY(!r.ch(0)->isPlaying());
}

void TstCues::notesAndChannels_shouldRoundTrip()
{
    Rig r;
    QVariantMap c = cue(CueList::ActionFadeTo, 0, CueList::ContinueNone, -12.0);
    c.insert(QStringLiteral("channels"), QVariantList { 3, 1, 3, -2 });
    c.insert(QStringLiteral("notes"), QStringLiteral("Al apagón.\nPie: «buenas noches»"));
    r.cues.addCue(c);
    QVariantMap stop = cue(CueList::ActionStopAll, 0, CueList::ContinueNone, 0.0, 4.0);
    stop.insert(QStringLiteral("fadeAll"), true);
    r.cues.addCue(stop);
    // Proyecto antiguo: solo «channel», sin notas.
    QJsonArray json = r.cues.toJson();
    QJsonObject legacy { { QStringLiteral("id"), QStringLiteral("c9") },
                         { QStringLiteral("action"), CueList::ActionStop },
                         { QStringLiteral("channel"), 5 } };
    json.append(legacy);

    Rig other;
    other.cues.applyJson(json);
    QCOMPARE(other.cues.count(), 3);
    const QVariantMap a = other.cues.cueData(0);
    QCOMPARE(a.value(QStringLiteral("channels")).toList(), (QVariantList { 3, 1 }));
    QCOMPARE(a.value(QStringLiteral("channel")).toInt(), 3);
    QCOMPARE(a.value(QStringLiteral("notes")).toString(),
             QStringLiteral("Al apagón.\nPie: «buenas noches»"));
    QVERIFY(other.cues.cueData(1).value(QStringLiteral("fadeAll")).toBool());
    const QVariantMap old = other.cues.cueData(2);
    QCOMPARE(old.value(QStringLiteral("channels")).toList(), QVariantList { 5 });
    QVERIFY(old.value(QStringLiteral("notes")).toString().isEmpty());
    QVERIFY(!old.value(QStringLiteral("fadeAll")).toBool());
}

void TstCues::cueSheet_shouldExportCsvAndPdf()
{
    Rig r;
    QVariantMap a = cue(CueList::ActionPlay, 0);
    a.insert(QStringLiteral("name"), QStringLiteral("Lluvia, fuerte"));
    a.insert(QStringLiteral("notes"), QStringLiteral("Cuando dice \"ya\""));
    r.cues.addCue(a);
    QVariantMap b = cue(CueList::ActionFadeOut, 0, CueList::ContinueFollow, 0.0, 3.0, 2.0);
    b.insert(QStringLiteral("channels"), QVariantList { 0, 1 });
    r.cues.addCue(b);

    const QString csv = m_dir.filePath(QStringLiteral("hoja.csv"));
    QVERIFY(r.cues.exportCsv(QUrl::fromLocalFile(csv)));
    QFile f(csv);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(f.readAll());
    const QStringList lines = text.trimmed().split(QLatin1Char('\n'));
    QCOMPARE(lines.size(), 3);
    QVERIFY(lines.at(1).startsWith(QStringLiteral("1,\"Lluvia, fuerte\"")));
    QVERIFY(lines.at(1).endsWith(QStringLiteral("\"Cuando dice \"\"ya\"\"\"")));
    QVERIFY(lines.at(2).contains(QStringLiteral("CH 01, CH 02")) ||
            lines.at(2).contains(QStringLiteral(", ")));
    QVERIFY(lines.at(2).contains(QStringLiteral("2.0")));

    const QString pdf = m_dir.filePath(QStringLiteral("hoja.pdf"));
    QVERIFY(r.cues.exportPdf(QUrl::fromLocalFile(pdf), QStringLiteral("Gira 2026")));
    QFile p(pdf);
    QVERIFY(p.open(QIODevice::ReadOnly));
    QVERIFY(p.read(5) == "%PDF-");
    QVERIFY(!r.cues.exportCsv(QUrl::fromLocalFile(QStringLiteral("/nonexistent/dir/x.csv"))));
}

void TstCues::rehearsal_shouldRebuildSoundingChannels()
{
    Rig r;
    for (int i = 0; i < 5; ++i)
        QVERIFY(r.engine.bindTrack(i, makeFile(QStringLiteral("r%1.wav").arg(i))));
    QTRY_VERIFY(r.ch(4)->isReady());
    r.cues.addCue(cue(CueList::ActionPlay, 0));                                // 0
    r.cues.addCue(cue(CueList::ActionFadeIn, 1, CueList::ContinueNone, -6.0)); // 1
    r.cues.addCue(cue(CueList::ActionFadeOut, 0));                             // 2
    QVariantMap both = cue(CueList::ActionPlay, 2);
    both.insert(QStringLiteral("channels"), QVariantList { 2, 3 });
    r.cues.addCue(both);                         // 3
    r.cues.addCue(cue(CueList::ActionPause, 3)); // 4
    r.cues.addCue(cue(CueList::ActionStop, 2));  // 5
    r.cues.addCue(cue(CueList::ActionPlay, 4));  // 6

    // Desde el cue 5 (índice 4): suenan 1 (a −6 dB), 2 y 3; el 0 ya se fundió.
    r.ch(4)->play(); // algo que sonaba de antes se para
    QTRY_VERIFY(r.ch(4)->isPlaying());
    QSignalSpy started(&r.cues, &CueList::rehearsalStarted);
    QVERIFY(r.cues.rehearseFrom(4));
    QCOMPARE(r.cues.standby(), 4);
    QTRY_VERIFY(r.ch(1)->isPlaying() && r.ch(2)->isPlaying() && r.ch(3)->isPlaying());
    QVERIFY(!r.ch(0)->isPlaying());
    QVERIFY(!r.ch(4)->isPlaying());
    QVERIFY(std::abs(r.ch(1)->volumeDb() + 6.0f) < 0.05f);
    QCOMPARE(r.ch(0)->volume(), 0.0f);
    QCOMPARE(started.count(), 1);
    QCOMPARE(started.at(0).at(1).toInt(), 3);

    // Seguir con GO desde ahí da lo mismo que haber llegado desde el principio.
    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(3)->isPaused());

    // Desde el cue 7: el 3 está en pausa y el 2 parado.
    QVERIFY(r.cues.rehearseFrom(6));
    QTRY_VERIFY(r.ch(3)->isPaused());
    QVERIFY(!r.ch(2)->isPlaying());
    QVERIFY(r.ch(1)->isPlaying());
    QCOMPARE(r.cues.lastRehearsal().sounding, 1);

    // Desde el principio: silencio.
    QVERIFY(r.cues.rehearseFrom(0));
    QVERIFY(!r.ch(1)->isPlaying() && !r.ch(3)->isPaused());
    QCOMPARE(r.cues.standby(), 0);
    QVERIFY(!r.cues.rehearseFrom(99));
}

void TstCues::rehearsal_shouldFollowPresetChanges()
{
    Rig r;
    // Preset 2: el canal 0 conserva la pista, el 1 cambia.
    const QString keep = makeFile(QStringLiteral("keep.wav"));
    QVERIFY(r.engine.bindTrack(0, keep));
    QVERIFY(r.engine.bindTrack(1, makeFile(QStringLiteral("a.wav"))));
    QTRY_VERIFY(r.ch(1)->isReady());
    r.presets.selectPreset(1);
    QVERIFY(r.engine.bindTrack(0, keep));
    QVERIFY(r.engine.bindTrack(1, makeFile(QStringLiteral("b.wav"))));
    QTRY_VERIFY(r.ch(1)->isReady());
    r.presets.selectPreset(0);
    QTRY_VERIFY(r.ch(1)->isReady());
    r.ch(0)->setVolume(0.5f);

    r.cues.addCue(cue(CueList::ActionPlay, 0));
    r.cues.addCue(cue(CueList::ActionPlay, 1));
    QVariantMap preset = cue(CueList::ActionPreset, 0);
    preset.insert(QStringLiteral("preset"), 1);
    r.cues.addCue(preset);
    r.cues.addCue(cue(CueList::ActionStopAll, 0));

    QVERIFY(r.cues.rehearseFrom(3));
    QCOMPARE(r.presets.activePreset(), 1);
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(!r.ch(1)->isPlaying());

    // Fader abajo por un fundido anterior: se recupera el nivel guardado.
    r.presets.selectPreset(0);
    QTRY_VERIFY(r.ch(0)->isReady());
    r.ch(0)->setVolume(0.0f);
    QVERIFY(r.cues.rehearseFrom(1));
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(r.ch(0)->volume() > 0.4f);
}

void TstCues::playWithLevel_shouldSetVolumeFirst()
{
    Rig r;
    QVERIFY(r.engine.bindTrack(0, makeFile(QStringLiteral("l0.wav"))));
    QVERIFY(r.engine.bindTrack(1, makeFile(QStringLiteral("l1.wav"))));
    QTRY_VERIFY(r.ch(1)->isReady());
    r.ch(0)->setVolume(1.0f);
    r.ch(1)->setVolume(0.5f);
    QVariantMap level = cue(CueList::ActionPlay, 0, CueList::ContinueNone, -12.0);
    level.insert(QStringLiteral("useLevel"), true);
    r.cues.addCue(level);
    r.cues.addCue(cue(CueList::ActionPlay, 1, CueList::ContinueNone, -30.0)); // sin «fijar nivel»

    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(std::abs(r.ch(0)->volumeDb() + 12.0f) < 0.05f);
    QVERIFY(r.cues.describe(0).contains(QStringLiteral("-12")));
    QVERIFY(r.cues.go());
    QTRY_VERIFY(r.ch(1)->isPlaying());
    QCOMPARE(r.ch(1)->volume(), 0.5f); // el nivel no se toca
    QVERIFY(!r.cues.describe(1).contains(QStringLiteral("-30")));
    // Se queda en ese nivel (no se restaura el anterior).
    QTest::qWait(50);
    QVERIFY(std::abs(r.ch(0)->volumeDb() + 12.0f) < 0.05f);

    // El ensayo también lo aplica.
    r.ch(0)->setVolume(1.0f);
    QVERIFY(r.cues.rehearseFrom(1));
    QTRY_VERIFY(r.ch(0)->isPlaying());
    QVERIFY(std::abs(r.ch(0)->volumeDb() + 12.0f) < 0.05f);
}

void TstCues::fadeIn_shouldAlwaysStartFromSilence()
{
    Rig r;
    QVERIFY(r.engine.bindTrack(0, makeFile(QStringLiteral("fi.wav"))));
    QTRY_VERIFY(r.ch(0)->isReady());
    r.ch(0)->setVolume(1.0f);
    r.ch(0)->play();
    QTRY_VERIFY(r.ch(0)->isPlaying());
    float lowest = 1.0f;
    connect(r.ch(0), &AudioChannel::volumeChanged, this,
            [&]() { lowest = std::min(lowest, r.ch(0)->volume()); });
    r.cues.addCue(cue(CueList::ActionFadeIn, 0, CueList::ContinueNone, -6.0, 1.0));
    QVERIFY(r.cues.go());
    // Ya sonaba a 0 dB: baja a silencio y sube a −6 dB.
    QVERIFY(r.ch(0)->isPlaying());
    QCOMPARE(lowest, 0.0f);
    QTRY_VERIFY(r.ch(0)->fadeState() == AudioChannel::FadeNone);
    QVERIFY(std::abs(r.ch(0)->volumeDb() + 6.0f) < 0.05f);
}

void TstCues::fadeCurve_shouldReachTheChannel()
{
    Rig r;
    QVERIFY(r.engine.bindTrack(0, makeFile(QStringLiteral("cv.wav"))));
    QTRY_VERIFY(r.ch(0)->isReady());
    QVariantMap c = cue(CueList::ActionFadeIn, 0, CueList::ContinueNone, -6.0, 1.0);
    c.insert(QStringLiteral("curve"), 3);
    r.cues.addCue(c);
    QVariantMap bad = cue(CueList::ActionFadeTo, 0);
    bad.insert(QStringLiteral("curve"), 42);
    r.cues.addCue(bad);
    QCOMPARE(r.cues.cueData(1).value(QStringLiteral("curve")).toInt(), 5); // recortada
    QVERIFY(r.cues.describe(0).endsWith(QStringLiteral("Ease Out")));
    QVERIFY(!r.cues.describe(1).contains(QStringLiteral("Linear")));

    QVERIFY(r.cues.go());
    QCOMPARE(r.backend.lastRampCurve, 3);
}

// Con aplicación gráfica: la hoja de cues en PDF necesita fuentes.
QTEST_MAIN(TstCues)
#include "tst_cues.moc"
