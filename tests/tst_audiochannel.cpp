// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "MockAudioBackend.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "TrackLibrary.h"

#include <QSignalSpy>
#include <QTemporaryFile>
#include <QtTest>

class TstAudioChannel : public QObject
{
    Q_OBJECT

private slots:
    void should_reportNoTrack_when_created();
    void should_clampVolume_when_valueExceedsMaximum();
    void should_notEmitSignal_when_volumeUnchanged();
    void should_emitVolumeChanged_when_volumeChanges();
    void should_haveTrack_when_bindValidFile();
    void should_failBind_when_fileDoesNotExist();
    void should_clampPan_when_outOfRange();
    void should_forwardLoop_toBackend_when_trackBound();
    void fadeIn_shouldStartPlayback_andRampInEngine();
    void fadeOut_toZero_shouldPauseWhenFinished();
    void setVolume_shouldInterruptFade();
    void cancelFade_shouldStopEngineRamp();
    void fadeWithoutTrack_shouldApplyTargetImmediately();
    void fade_shouldFinish_viaWatchdog_whenEngineSilent();
};

namespace {
struct Rig
{
    MockAudioBackend backend;
    MasterBus master { &backend };
    TrackLibrary lib;
    AudioEngine engine { &backend, &master, &lib };
    QTemporaryFile file;
    AudioChannel* ch { nullptr };

    explicit Rig(bool bind = true)
    {
        backend.rampTimeScale = 0.05; // fundidos simulados 20 veces más rápidos
        if (bind) {
            file.open();
            engine.bindTrack(0, file.fileName());
        }
        ch = engine.channelAt(0);
    }
};
}

void TstAudioChannel::fadeIn_shouldStartPlayback_andRampInEngine()
{
    Rig rig;
    rig.ch->setVolume(0.0f);
    rig.ch->setFadeMax(0.9f);
    rig.ch->setFadeSeconds(3);
    rig.ch->setFadeMode(4);
    QSignalSpy finished(rig.ch, &AudioChannel::fadeFinished);

    rig.ch->fadeIn();
    QVERIFY(rig.ch->isPlaying());
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeIn));
    QCOMPARE(rig.backend.lastRampVoice, rig.ch->voiceId());
    QCOMPARE(rig.backend.lastRampTarget, 0.9f);
    QCOMPARE(rig.backend.lastRampSeconds, 3.0);
    QCOMPARE(rig.backend.lastRampCurve, 4);

    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toBool(), true);
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeNone));
    QCOMPARE(rig.ch->volume(), 0.9f);
}

void TstAudioChannel::fadeOut_toZero_shouldPauseWhenFinished()
{
    Rig rig;
    rig.ch->setVolume(0.8f);
    rig.ch->play();
    rig.ch->setFadeMin(0.0f);
    rig.ch->setFadeSeconds(1);
    rig.ch->fadeOut();
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeOut));
    QTRY_VERIFY(rig.ch->isPaused());
    QCOMPARE(rig.ch->volume(), 0.0f);
}

void TstAudioChannel::setVolume_shouldInterruptFade()
{
    Rig rig;
    rig.ch->setFadeSeconds(10);
    rig.ch->fadeIn();
    QSignalSpy finished(rig.ch, &AudioChannel::fadeFinished);
    rig.ch->setVolume(0.4f);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toBool(), false);
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeNone));
    QCOMPARE(rig.backend.lastVolume, 0.4f);
}

void TstAudioChannel::cancelFade_shouldStopEngineRamp()
{
    Rig rig;
    rig.ch->setFadeSeconds(10);
    rig.ch->fadeIn();
    rig.ch->cancelFade();
    QCOMPARE(rig.backend.cancelRampCount, 1);
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeNone));
}

void TstAudioChannel::fadeWithoutTrack_shouldApplyTargetImmediately()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QSignalSpy finished(&ch, &AudioChannel::fadeFinished);
    ch.fadeTo(0.25f, 2.0, 0, false);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(ch.volume(), 0.25f);
    QCOMPARE(backend.rampCount, 0);
}

void TstAudioChannel::fade_shouldFinish_viaWatchdog_whenEngineSilent()
{
    // Sin dispositivo de audio el motor nunca confirma el final: el canal no
    // debe quedarse "fundiendo" para siempre.
    Rig rig;
    rig.backend.rampTimeScale = 1000.0; // el motor simulado no contesta a tiempo
    rig.ch->setVolume(0.0f);
    rig.ch->fadeTo(0.6f, 0.0, 0, false);
    QCOMPARE(rig.ch->fadeState(), int(AudioChannel::FadeIn));
    QTRY_COMPARE_WITH_TIMEOUT(rig.ch->fadeState(), int(AudioChannel::FadeNone), 3000);
    QCOMPARE(rig.ch->volume(), 0.6f);
}

void TstAudioChannel::should_reportNoTrack_when_created()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QVERIFY(!ch.hasTrack());
    QVERIFY(!ch.isPlaying());
    QCOMPARE(ch.name(), QStringLiteral("CH 01"));
}

void TstAudioChannel::should_clampVolume_when_valueExceedsMaximum()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    ch.setVolume(3.0f);
    QCOMPARE(ch.volume(), 1.0f);
}

void TstAudioChannel::should_notEmitSignal_when_volumeUnchanged()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    ch.setVolume(0.5f);
    QSignalSpy spy(&ch, &AudioChannel::volumeChanged);
    ch.setVolume(0.5f);
    QCOMPARE(spy.count(), 0);
}

void TstAudioChannel::should_emitVolumeChanged_when_volumeChanges()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QSignalSpy spy(&ch, &AudioChannel::volumeChanged);
    ch.setVolume(0.3f);
    QCOMPARE(spy.count(), 1);
}

void TstAudioChannel::should_haveTrack_when_bindValidFile()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QSignalSpy spy(&ch, &AudioChannel::hasTrackChanged);
    QVERIFY(ch.bindTrack(file.fileName()));
    QVERIFY(ch.hasTrack());
    QCOMPARE(spy.count(), 1);
}

void TstAudioChannel::should_failBind_when_fileDoesNotExist()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QSignalSpy errorSpy(&ch, &AudioChannel::errorOccurred);
    QVERIFY(!ch.bindTrack(QStringLiteral("/no/such/file.wav")));
    QVERIFY(!ch.hasTrack());
    QCOMPARE(errorSpy.count(), 1);
}

void TstAudioChannel::should_clampPan_when_outOfRange()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    ch.setPan(5.0f);
    QCOMPARE(ch.pan(), 1.0f);
    ch.setPan(-5.0f);
    QCOMPARE(ch.pan(), -1.0f);
}

void TstAudioChannel::should_forwardLoop_toBackend_when_trackBound()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    QVERIFY(ch.bindTrack(file.fileName()));

    QSignalSpy spy(&ch, &AudioChannel::loopChanged);
    ch.setLoop(true);
    QVERIFY(ch.loop());
    QVERIFY(backend.lastLooping);
    QCOMPARE(spy.count(), 1);

    ch.setLoop(true);
    QCOMPARE(spy.count(), 1);
}

QTEST_MAIN(TstAudioChannel)
#include "tst_audiochannel.moc"
