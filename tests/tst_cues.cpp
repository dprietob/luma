// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Lista de cues (fase 3): una función completa se ejecuta solo con GO,
// continuaciones automáticas, espera previa, BACK, pánico y persistencia.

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

QTEST_GUILESS_MAIN(TstCues)
#include "tst_cues.moc"
