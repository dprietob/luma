// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "MockAudioBackend.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "TrackLibrary.h"
#include "dsp/Decibels.h"

#include <QSignalSpy>
#include <QTemporaryDir>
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
    void bind_shouldGoLoadingThenReady_asynchronously();
    void bind_shouldEndInError_when_backendFailsToDecode();
    void bind_shouldKeepPathInError_when_fileMissing();
    void rebind_whileLoading_shouldIgnoreStaleVoice();
    void volumeDb_shouldMapToLinearGain();
    void solo_shouldSilenceOtherChannels_withoutTouchingFaders();
    void mute_and_pfl_shouldReachBackend_onBind();
    void meter_shouldHoldPeak_andLatchClip();
    void normalize_shouldApplyTrim_fromMeasuredLoudness();
    void armedStart_shouldMarkChannelPlaying_whenEngineFires();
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
    // El fader llega hasta +6 dB (ganancia ×1,995).
    ch.setVolume(3.0f);
    QCOMPARE(ch.volume(), dsp::maxFaderGain());
    QCOMPARE(ch.volumeDb(), 6.0f);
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

void TstAudioChannel::bind_shouldGoLoadingThenReady_asynchronously()
{
    Rig rig(false);
    rig.backend.asyncLoadDelayMs = 30;
    rig.file.open();
    QSignalSpy states(rig.ch, &AudioChannel::loadStateChanged);

    QVERIFY(rig.engine.bindTrack(0, rig.file.fileName()));
    QCOMPARE(rig.ch->loadState(), int(AudioChannel::LoadLoading));
    QVERIFY(rig.ch->hasTrack());
    QVERIFY(!rig.ch->isReady());

    QTRY_COMPARE(rig.ch->loadState(), int(AudioChannel::LoadReady));
    QVERIFY(rig.ch->isReady());
    QCOMPARE(states.count(), 2);
}

void TstAudioChannel::bind_shouldEndInError_when_backendFailsToDecode()
{
    Rig rig(false);
    rig.file.open();
    rig.backend.failingPaths << rig.file.fileName();
    QSignalSpy errors(rig.ch, &AudioChannel::errorOccurred);

    QVERIFY(rig.engine.bindTrack(0, rig.file.fileName()));
    QTRY_COMPARE(rig.ch->loadState(), int(AudioChannel::LoadError));
    QVERIFY(!rig.ch->hasTrack());
    QCOMPARE(errors.count(), 1);
}

void TstAudioChannel::bind_shouldKeepPathInError_when_fileMissing()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    const QString gone = QStringLiteral("/no/such/file.wav");
    QVERIFY(!ch.bindTrack(gone));
    // Se conserva la ruta para poder reubicar la pista después.
    QCOMPARE(ch.filePath(), gone);
    QCOMPARE(ch.loadState(), int(AudioChannel::LoadError));
    QCOMPARE(backend.asyncLoads, 0);
}

void TstAudioChannel::rebind_whileLoading_shouldIgnoreStaleVoice()
{
    Rig rig(false);
    rig.backend.asyncLoadDelayMs = 40;
    QTemporaryFile first;
    QTemporaryFile second;
    QVERIFY(first.open());
    QVERIFY(second.open());

    QVERIFY(rig.engine.bindTrack(0, first.fileName()));
    const int staleVoice = rig.ch->voiceId();
    QVERIFY(rig.engine.bindTrack(0, second.fileName()));
    QVERIFY(rig.ch->voiceId() != staleVoice);

    QTRY_VERIFY(rig.ch->isReady());
    QCOMPARE(rig.ch->filePath(), second.fileName());
    QTest::qWait(60); // el aviso tardío de la primera voz no debe cambiar nada
    QCOMPARE(rig.ch->filePath(), second.fileName());
    QVERIFY(rig.ch->isReady());
    QVERIFY(!rig.backend.isLoaded(staleVoice));
}

void TstAudioChannel::volumeDb_shouldMapToLinearGain()
{
    MockAudioBackend backend;
    AudioChannel ch(0, &backend);
    ch.setVolumeDb(-6.0f);
    QVERIFY(qAbs(ch.volume() - 0.501187f) < 1e-4f);
    QVERIFY(qAbs(ch.volumeDb() - (-6.0f)) < 1e-3f);
    ch.setVolumeDb(dsp::k_SilenceDb);
    QCOMPARE(ch.volume(), 0.0f);
    QCOMPARE(ch.volumeDb(), dsp::k_SilenceDb);
    ch.setVolume(1.0f);
    QCOMPARE(ch.volumeDb(), 0.0f);
}

void TstAudioChannel::solo_shouldSilenceOtherChannels_withoutTouchingFaders()
{
    Rig rig(false);
    QTemporaryFile a;
    QTemporaryFile b;
    QVERIFY(a.open());
    QVERIFY(b.open());
    QVERIFY(rig.engine.bindTrack(0, a.fileName()));
    QVERIFY(rig.engine.bindTrack(1, b.fileName()));
    AudioChannel* ch0 = rig.engine.channelAt(0);
    AudioChannel* ch1 = rig.engine.channelAt(1);
    ch1->setVolume(0.7f);

    ch0->setSolo(true);
    QVERIFY(rig.engine.anySolo());
    QVERIFY(ch0->audible());
    QVERIFY(!ch1->audible());
    QCOMPARE(rig.backend.mutedVoices.value(ch1->voiceId()), true);
    QCOMPARE(rig.backend.mutedVoices.value(ch0->voiceId()), false);
    QCOMPARE(ch1->volume(), 0.7f); // el fader no se toca

    ch1->setSolo(true); // dos en solo: suenan los dos
    QVERIFY(ch1->audible());
    ch0->setSolo(false);
    ch1->setSolo(false);
    QVERIFY(!rig.engine.anySolo());
    QVERIFY(ch0->audible() && ch1->audible());

    ch1->setMuted(true);
    QVERIFY(!ch1->audible());
    QCOMPARE(rig.backend.mutedVoices.value(ch1->voiceId()), true);
}

void TstAudioChannel::mute_and_pfl_shouldReachBackend_onBind()
{
    Rig rig(false);
    rig.ch->setMuted(true);
    rig.ch->setPfl(true);
    rig.file.open();
    QVERIFY(rig.engine.bindTrack(0, rig.file.fileName()));
    // Se aplican al crear la voz, aunque se fijaran antes de tener pista.
    QCOMPARE(rig.backend.mutedVoices.value(rig.ch->voiceId()), true);
    QCOMPARE(rig.backend.pflVoices.value(rig.ch->voiceId()), true);
}

void TstAudioChannel::meter_shouldHoldPeak_andLatchClip()
{
    Rig rig;
    rig.ch->play();
    rig.ch->updateVuLevel(0.5f, 0.25f);
    QVERIFY(qAbs(rig.ch->peakDb() - (-6.02f)) < 0.01f);
    QVERIFY(qAbs(rig.ch->peakHoldDb() - (-6.02f)) < 0.01f);

    // Al bajar, el pico se mantiene un tiempo y después cae poco a poco.
    rig.ch->updateVuLevel(0.1f, 0.1f);
    QVERIFY(qAbs(rig.ch->peakDb() - (-20.0f)) < 0.01f);
    QVERIFY(qAbs(rig.ch->peakHoldDb() - (-6.02f)) < 0.01f);
    for (int i = 0; i < dsp::PeakMeter::k_HoldTicks + 10; ++i) rig.ch->updateVuLevel(0.1f, 0.1f);
    QVERIFY(rig.ch->peakHoldDb() < -6.5f);
    QVERIFY(!rig.ch->clipped());

    rig.ch->updateVuLevel(1.2f, 0.3f); // por encima de 0 dBFS
    QVERIFY(rig.ch->clipped());
    QVERIFY(rig.ch->peakDb() > 1.0f);
    rig.ch->updateVuLevel(0.1f, 0.1f);
    QVERIFY(rig.ch->clipped()); // se queda marcado
    rig.ch->resetClip();
    QVERIFY(!rig.ch->clipped());
}

void TstAudioChannel::normalize_shouldApplyTrim_fromMeasuredLoudness()
{
    Rig rig(false);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("track.wav"));
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    QVERIFY(rig.lib.restoreTrack(path, 1000)); // con duración: sin sondeo
    QVERIFY(rig.engine.bindTrack(0, path));
    rig.backend.loudness.insert(rig.ch->voiceId(), -26.0);
    QTRY_VERIFY(rig.ch->isReady());

    // Medida al cargar y guardada en la biblioteca; sin normalizar, 0 dB.
    QCOMPARE(rig.lib.loudnessOf(path), -26.0);
    QCOMPARE(rig.ch->loudnessLufs(), -26.0);
    QCOMPARE(rig.ch->trimDb(), 0.0f);

    rig.lib.setNormalize(path, true); // objetivo por defecto −18 LUFS
    QCOMPARE(rig.ch->trimDb(), 8.0f);
    QVERIFY(qAbs(rig.backend.trims.value(rig.ch->voiceId()) - dsp::dbToGain(8.0f)) < 1e-5f);

    rig.engine.setLoudnessTarget(-23.0);
    QCOMPARE(rig.ch->trimDb(), 3.0f);

    rig.lib.setLoudness(path, -50.0); // muy bajo: la subida se limita a +12 dB
    QCOMPARE(rig.ch->trimDb(), AudioEngine::k_MaxTrimBoostDb);
}

void TstAudioChannel::armedStart_shouldMarkChannelPlaying_whenEngineFires()
{
    Rig rig;
    QTRY_VERIFY(rig.ch->isReady());
    QSignalSpy fired(rig.ch, &AudioChannel::armedStartFired);
    QVERIFY(rig.ch->armStart(99, IAudioBackend::ArmBeforeEnd, 1.5));
    QCOMPARE(rig.backend.armed.value(rig.ch->voiceId()).watch, 99);
    QCOMPARE(rig.backend.armed.value(rig.ch->voiceId()).seconds, 1.5);
    QVERIFY(!rig.ch->isPlaying());

    rig.backend.fireArmed(rig.ch->voiceId());
    QTRY_VERIFY(rig.ch->isPlaying());
    QCOMPARE(fired.count(), 1);
    QVERIFY(!rig.ch->armStart(99, 0, 1.0)); // ya está sonando
}

QTEST_MAIN(TstAudioChannel)
#include "tst_audiochannel.moc"
