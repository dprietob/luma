// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AudioChannel.h"

#include "dsp/Decibels.h"

#include "ChannelEffects.h"
#include "interfaces/IAudioBackend.h"

#include <QFileInfo>
#include <QLoggingCategory>

#include <algorithm>
#include <cmath>

Q_LOGGING_CATEGORY(lcAudioChannel, "luma.audio.channel")

AudioChannel::AudioChannel(int id, IAudioBackend* backend, QObject* parent)
    : QObject(parent)
    , m_id(id)
    , m_backend(backend)
{
    Q_ASSERT_X(m_backend != nullptr, "AudioChannel", "backend must be injected");

    m_name = defaultName(m_id);
    m_effects = new ChannelEffects(m_backend, this);
    m_timeline = new TrackTimeline(m_backend, this);

    m_fadeWatchdog.setSingleShot(true);
    connect(&m_fadeWatchdog, &QTimer::timeout, this, [this]() {
        if (m_fadeState == FadeNone) return;
        qCWarning(lcAudioChannel) << "channel" << m_id
                                  << "fade not confirmed by the audio engine; finishing it";
        finishFade(true);
        applyEffectiveVolume();
    });
}

QString AudioChannel::defaultName(int id)
{
    return QStringLiteral("CH %1").arg(id + 1, 2, 10, QLatin1Char('0'));
}

QColor AudioChannel::defaultColor() { return QColor(0xE8, 0x60, 0x1C); }

AudioChannel::~AudioChannel()
{
    if (m_backend && m_voiceId != IAudioBackend::k_InvalidVoice) {
        m_backend->releaseSource(m_voiceId);
    }
}

// --- Getters ---

int AudioChannel::id() const { return m_id; }
int AudioChannel::voiceId() const { return m_voiceId; }
QString AudioChannel::name() const { return m_name; }
QString AudioChannel::filePath() const { return m_filePath; }
bool AudioChannel::hasTrack() const { return !m_filePath.isEmpty() && m_loadState != LoadError; }
int AudioChannel::loadState() const { return m_loadState; }
float AudioChannel::loadProgress() const { return m_loadProgress; }
bool AudioChannel::isReady() const { return m_loadState == LoadReady; }
float AudioChannel::volume() const { return m_volume; }
float AudioChannel::pan() const { return m_pan; }
QColor AudioChannel::color() const { return m_color; }
bool AudioChannel::loop() const { return m_loop; }
bool AudioChannel::aux() const { return m_output == 1; }
int AudioChannel::output() const { return m_output; }
bool AudioChannel::isPlaying() const { return m_isPlaying; }
bool AudioChannel::isPaused() const { return m_isPaused; }
int AudioChannel::fadeSeconds() const { return m_fadeSeconds; }
int AudioChannel::fadeMode() const { return m_fadeMode; }
int AudioChannel::fadeState() const { return m_fadeState; }
bool AudioChannel::isFading() const { return m_fadeState != FadeNone; }
float AudioChannel::fadeMax() const { return m_fadeMax; }
float AudioChannel::fadeMin() const { return m_fadeMin; }
float AudioChannel::vuLeft() const { return m_vuLeft; }
float AudioChannel::vuRight() const { return m_vuRight; }
float AudioChannel::progress() const { return m_progress; }
ChannelEffects* AudioChannel::effects() const { return m_effects; }
TrackTimeline* AudioChannel::timeline() const { return m_timeline; }

// --- Setters con emisión condicional ---

void AudioChannel::setName(const QString& name)
{
    if (m_name == name) return;
    m_name = name;
    emit nameChanged();
}

void AudioChannel::setVolume(float volume)
{
    const float clamped = std::clamp(volume, 0.0f, dsp::maxFaderGain());
    // Mover el volumen a mano interrumpe cualquier fundido en curso.
    const bool wasFading = m_fadeState != FadeNone;
    if (wasFading) finishFade(false);
    if (qFuzzyCompare(m_volume, clamped) && !wasFading) return;
    m_volume = clamped;
    applyEffectiveVolume();
    qCDebug(lcAudioChannel) << "channel" << m_id << "volume ->" << m_volume;
    emit volumeChanged();
}

float AudioChannel::fadeTarget() const { return m_fadeTarget; }
float AudioChannel::fadeTargetDb() const { return dsp::gainToDb(m_fadeTarget); }

float AudioChannel::volumeDb() const { return dsp::gainToDb(m_volume); }

void AudioChannel::setVolumeDb(float db) { setVolume(dsp::dbToGain(db)); }

bool AudioChannel::muted() const { return m_muted; }
bool AudioChannel::solo() const { return m_solo; }
bool AudioChannel::pfl() const { return m_pfl; }
bool AudioChannel::audible() const { return !m_muted && !m_soloSilenced; }

void AudioChannel::setMuted(bool muted)
{
    if (m_muted == muted) return;
    const bool wasAudible = audible();
    m_muted = muted;
    applyMute();
    emit mutedChanged();
    if (wasAudible != audible()) emit audibleChanged();
}

void AudioChannel::setSolo(bool solo)
{
    if (m_solo == solo) return;
    m_solo = solo;
    emit soloChanged(); // AudioEngine recalcula quién queda silenciado
}

void AudioChannel::setSoloSilenced(bool silenced)
{
    if (m_soloSilenced == silenced) return;
    const bool wasAudible = audible();
    m_soloSilenced = silenced;
    applyMute();
    if (wasAudible != audible()) emit audibleChanged();
}

void AudioChannel::setPfl(bool pfl)
{
    if (m_pfl == pfl) return;
    m_pfl = pfl;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->setVoicePfl(m_voiceId, m_pfl);
    emit pflChanged();
}

float AudioChannel::peakDb() const { return m_meter.peakDb(); }
float AudioChannel::peakHoldDb() const { return m_meter.holdDb(); }
bool AudioChannel::clipped() const { return m_meter.clipped(); }

void AudioChannel::resetClip()
{
    if (m_meter.resetClip()) emit meterChanged();
}

double AudioChannel::loudnessLufs() const { return m_loudnessLufs; }
float AudioChannel::trimDb() const { return m_trimDb; }

void AudioChannel::setLoudness(double lufs, float trimDb)
{
    const bool same =
        (lufs == m_loudnessLufs || (std::isnan(lufs) && std::isnan(m_loudnessLufs))) &&
        trimDb == m_trimDb;
    m_loudnessLufs = lufs;
    m_trimDb = trimDb;
    if (m_voiceId != IAudioBackend::k_InvalidVoice)
        m_backend->setVoiceTrim(m_voiceId, dsp::dbToGain(m_trimDb));
    if (!same) emit loudnessChanged();
}

bool AudioChannel::armStart(int watchVoiceId, int mode, double seconds)
{
    if (!hasTrack() || m_isPlaying || watchVoiceId == IAudioBackend::k_InvalidVoice) return false;
    applyEffectiveVolume();
    m_backend->armVoiceStart(m_voiceId, watchVoiceId, mode, seconds);
    m_armed = true;
    return true;
}

void AudioChannel::cancelArm()
{
    if (!m_armed) return;
    m_armed = false;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->cancelVoiceArm(m_voiceId);
}

bool AudioChannel::isArmed() const { return m_armed; }

void AudioChannel::onArmedStartFired()
{
    if (!m_armed) return;
    m_armed = false;
    if (m_isPaused) {
        m_isPaused = false;
        emit isPausedChanged();
    }
    setPlaying(true);
    emit armedStartFired();
}

void AudioChannel::setColor(const QColor& color)
{
    if (m_color == color) return;
    m_color = color;
    emit colorChanged();
}

void AudioChannel::setLoop(bool loop)
{
    if (m_loop == loop) return;
    m_loop = loop;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) {
        m_backend->setVoiceLooping(m_voiceId, m_loop);
    }
    emit loopChanged();
}

int AudioChannel::outputFromJson(const QJsonObject& o)
{
    if (o.contains(QStringLiteral("output")))
        return std::clamp(o.value(QStringLiteral("output")).toInt(0), 0, k_MaxOutputs - 1);
    return o.value(QStringLiteral("aux")).toBool(false) ? 1 : 0;
}

void AudioChannel::setAux(bool aux) { setOutput(aux ? 1 : 0); }

void AudioChannel::setOutput(int output)
{
    output = std::clamp(output, 0, k_MaxOutputs - 1);
    if (m_output == output) return;
    m_output = output;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->setVoiceOutput(m_voiceId, m_output);
    emit auxChanged();
}

void AudioChannel::setFadeSeconds(int seconds)
{
    const int clamped = std::max(0, seconds);
    if (m_fadeSeconds == clamped) return;
    m_fadeSeconds = clamped;
    emit fadeSecondsChanged();
}

void AudioChannel::setFadeMode(int mode)
{
    const int clamped = std::max(0, mode);
    if (m_fadeMode == clamped) return;
    m_fadeMode = clamped;
    emit fadeModeChanged();
}

void AudioChannel::setFadeMax(float value)
{
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    if (qFuzzyCompare(m_fadeMax, clamped)) return;
    m_fadeMax = clamped;
    emit fadeMaxChanged();
}

void AudioChannel::setFadeMin(float value)
{
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    if (qFuzzyCompare(m_fadeMin, clamped)) return;
    m_fadeMin = clamped;
    emit fadeMinChanged();
}

void AudioChannel::setPan(float pan)
{
    const float clamped = std::clamp(pan, -1.0f, 1.0f);
    if (qFuzzyCompare(m_pan, clamped)) return;
    m_pan = clamped;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) {
        m_backend->setVoicePan(m_voiceId, m_pan);
    }
    emit panChanged();
}

// --- Vinculación de pista ---

bool AudioChannel::bindTrack(const QString& filePath)
{
    const bool hadTrack = hasTrack();
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->releaseSource(m_voiceId);
    clearVoice();
    m_filePath = filePath;

    if (!QFileInfo::exists(filePath)) {
        qCWarning(lcAudioChannel) << "channel" << m_id << "file not found:" << filePath;
        setLoadState(LoadError);
        emit filePathChanged();
        if (hadTrack) emit hasTrackChanged();
        emit errorOccurred(tr("File not found: %1").arg(filePath));
        return false;
    }

    // La carga es asíncrona: la voz existe ya y acumula las órdenes (volumen,
    // efectos, región, play) hasta que el audio esté decodificado.
    m_voiceId = m_backend->loadSourceAsync(filePath);
    setLoadProgress(0.0f);
    setLoadState(LoadLoading);
    pushVoiceParams();
    m_effects->setVoiceId(m_voiceId);
    m_timeline->bindVoice(m_voiceId);

    emit filePathChanged();
    emit hasTrackChanged();
    qCDebug(lcAudioChannel) << "channel" << m_id << "loading:" << filePath;
    return true;
}

void AudioChannel::onVoiceReady()
{
    if (m_loadState != LoadLoading) return;
    setLoadProgress(1.0f);
    setLoadState(LoadReady);
    m_timeline->refreshFromVoice();
    qCDebug(lcAudioChannel) << "channel" << m_id << "ready:" << m_filePath;
}

void AudioChannel::onVoiceFailed(const QString& error)
{
    qCWarning(lcAudioChannel) << "channel" << m_id << "could not load" << m_filePath << ":"
                              << error;
    // El backend ya ha retirado la voz.
    clearVoice();
    dropFade();
    if (m_isPaused) {
        m_isPaused = false;
        emit isPausedChanged();
    }
    setPlaying(false);
    setLoadState(LoadError);
    emit hasTrackChanged();
    emit errorOccurred(tr("Could not load file: %1").arg(m_filePath));
}

void AudioChannel::onVoiceLoadProgress(float progress)
{
    if (m_loadState == LoadLoading) setLoadProgress(progress);
}

void AudioChannel::clearVoice()
{
    m_armed = false;
    m_voiceId = IAudioBackend::k_InvalidVoice;
    m_effects->setVoiceId(IAudioBackend::k_InvalidVoice);
    m_timeline->unbindVoice();
}

void AudioChannel::setLoadState(LoadState state)
{
    if (m_loadState == state) return;
    m_loadState = state;
    emit loadStateChanged();
}

void AudioChannel::setLoadProgress(float progress)
{
    const float clamped = std::clamp(progress, 0.0f, 1.0f);
    if (qFuzzyCompare(1.0f + m_loadProgress, 1.0f + clamped)) return;
    m_loadProgress = clamped;
    emit loadProgressChanged();
}

void AudioChannel::reset()
{
    dropFade();
    resetTransport();
    m_effects->resetAll();
    m_timeline->reset();
    m_timeline->setRegionEnabled(true);
    setVolume(k_DefaultVolume);
    setPan(0.0f);
    setLoop(false);
    setOutput(0);
    setFadeSeconds(k_DefaultFadeSeconds);
    setFadeMode(0);
    setFadeMax(1.0f);
    setFadeMin(0.0f);
    setMuted(false);
    setSolo(false);
    setPfl(false);
}

void AudioChannel::releaseAudio()
{
    if (m_filePath.isEmpty()) return;
    const bool hadTrack = hasTrack();
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->releaseSource(m_voiceId);
    dropFade();
    clearVoice();
    m_filePath.clear();
    setLoadProgress(0.0f);
    setLoadState(LoadEmpty);
    emit filePathChanged();
    if (hadTrack) emit hasTrackChanged();
}

void AudioChannel::detachVoice(double fadeSeconds)
{
    if (m_filePath.isEmpty()) return;
    const bool hadTrack = hasTrack();
    if (m_voiceId != IAudioBackend::k_InvalidVoice)
        m_backend->fadeOutAndRelease(m_voiceId, std::max(0.0, fadeSeconds));
    dropFade();
    clearVoice();
    if (m_isPaused) {
        m_isPaused = false;
        emit isPausedChanged();
    }
    setPlaying(false);
    updateVuLevel(0.0f, 0.0f);
    m_progress = 0.0f;
    emit progressChanged();
    m_filePath.clear();
    setLoadProgress(0.0f);
    setLoadState(LoadEmpty);
    emit filePathChanged();
    if (hadTrack) emit hasTrackChanged();
}

void AudioChannel::unbindTrack()
{
    if (m_filePath.isEmpty()) return;
    reset();
    releaseAudio();
}

void AudioChannel::setPlayhead(double seconds)
{
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->setVoicePlayhead(m_voiceId, seconds);
}

QJsonObject AudioChannel::captureState() const
{
    QJsonObject o;
    o[QStringLiteral("volume")] = m_volume;
    o[QStringLiteral("pan")] = m_pan;
    o[QStringLiteral("loop")] = m_loop;
    o[QStringLiteral("aux")] = m_output == 1; // versiones anteriores
    o[QStringLiteral("output")] = m_output;
    o[QStringLiteral("muted")] = m_muted;
    o[QStringLiteral("solo")] = m_solo;
    o[QStringLiteral("fadeSeconds")] = m_fadeSeconds;
    o[QStringLiteral("fadeMode")] = m_fadeMode;
    o[QStringLiteral("fadeMax")] = m_fadeMax;
    o[QStringLiteral("fadeMin")] = m_fadeMin;
    o[QStringLiteral("effects")] = m_effects->toJson();
    o[QStringLiteral("region")] = m_timeline->toJson();
    o[QStringLiteral("playing")] = m_isPlaying;
    const double duration = m_timeline->durationSeconds();
    o[QStringLiteral("positionSeconds")] =
        (m_isPlaying || m_isPaused) ? m_progress * duration : 0.0;
    return o;
}

void AudioChannel::restoreState(const QJsonObject& state, bool restoreTransport)
{
    stop();
    setVolume(static_cast<float>(state.value(QStringLiteral("volume")).toDouble(k_DefaultVolume)));
    setPan(static_cast<float>(state.value(QStringLiteral("pan")).toDouble(0.0)));
    setLoop(state.value(QStringLiteral("loop")).toBool(false));
    setOutput(outputFromJson(state));
    setMuted(state.value(QStringLiteral("muted")).toBool(false));
    setSolo(state.value(QStringLiteral("solo")).toBool(false));
    setFadeSeconds(state.value(QStringLiteral("fadeSeconds")).toInt(k_DefaultFadeSeconds));
    setFadeMode(state.value(QStringLiteral("fadeMode")).toInt(0));
    setFadeMax(static_cast<float>(state.value(QStringLiteral("fadeMax")).toDouble(1.0)));
    setFadeMin(static_cast<float>(state.value(QStringLiteral("fadeMin")).toDouble(0.0)));
    m_effects->applyJson(state.value(QStringLiteral("effects")).toObject());
    m_timeline->applyJson(state.value(QStringLiteral("region")).toObject());

    if (restoreTransport && state.value(QStringLiteral("playing")).toBool(false)) {
        setPlayhead(state.value(QStringLiteral("positionSeconds")).toDouble(0.0));
        play();
    }
}

// --- IPlayable ---

void AudioChannel::play()
{
    if (!hasTrack()) return;
    applyEffectiveVolume();
    m_backend->playVoice(m_voiceId, !m_isPaused);
    m_isPaused = false;
    emit isPausedChanged();
    setPlaying(true);
}

void AudioChannel::stop()
{
    dropFade();
    m_armed = false;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) {
        m_backend->stopVoice(m_voiceId);
    }
    m_isPaused = false;
    emit isPausedChanged();
    setPlaying(false);
}

void AudioChannel::pause()
{
    if (!m_isPlaying) return;
    m_backend->pauseVoice(m_voiceId);
    m_isPaused = true;
    emit isPausedChanged();
    setPlaying(false);
}

void AudioChannel::updateVuLevel(float left, float right)
{
    const float l = std::clamp(left, 0.0f, 1.0f);
    const float r = std::clamp(right, 0.0f, 1.0f);
    // El medidor en dBFS usa el pico sin recortar (puede pasar de 0 dBFS).
    const bool meterMoved = (left <= 0.0f && right <= 0.0f && !m_isPlaying)
                                ? m_meter.reset()
                                : m_meter.update(std::max(0.0f, left), std::max(0.0f, right));
    if (meterMoved) emit meterChanged();
    if (qFuzzyCompare(m_vuLeft, l) && qFuzzyCompare(m_vuRight, r)) return;
    m_vuLeft = l;
    m_vuRight = r;
    emit vuLevelChanged();
}

void AudioChannel::updateProgress(float progress)
{
    const float clamped = std::clamp(progress, 0.0f, 1.0f);
    if (qFuzzyCompare(m_progress, clamped)) return;
    m_progress = clamped;
    emit progressChanged();
}

void AudioChannel::resetTransport()
{
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->stopVoice(m_voiceId);
    if (m_isPaused) {
        m_isPaused = false;
        emit isPausedChanged();
    }
    setPlaying(false);
    updateVuLevel(0.0f, 0.0f);
    m_progress = 0.0f;
    emit progressChanged();
}

// --- Fundidos ---

void AudioChannel::fadeIn()
{
    if (!hasTrack()) return;
    if (!m_isPlaying) play();
    fadeTo(m_fadeMax, m_fadeSeconds, m_fadeMode, false, FadeIn);
}

void AudioChannel::fadeOut()
{
    if (!hasTrack()) return;
    fadeTo(m_fadeMin, m_fadeSeconds, m_fadeMode, m_fadeMin <= 0.0001f, FadeOut);
}

void AudioChannel::fadeTo(float target, double seconds, int mode, bool pauseAtEnd, FadeState state)
{
    const float clamped = std::clamp(target, 0.0f, dsp::maxFaderGain());
    if (m_fadeState != FadeNone) finishFade(false);

    m_fadeTarget = clamped;
    m_fadePauseAtEnd = pauseAtEnd;
    if (m_voiceId == IAudioBackend::k_InvalidVoice) {
        // Sin pista no hay nada que fundir: se aplica el destino directamente.
        m_volume = clamped;
        emit volumeChanged();
        setFadeState(state == FadeNone ? FadeIn : state);
        finishFade(true);
        return;
    }

    setFadeState(state == FadeNone ? FadeIn : state);
    m_backend->rampVoiceVolume(m_voiceId, clamped, std::max(0.0, seconds), mode);
    m_fadeWatchdog.start(static_cast<int>(std::max(0.0, seconds) * 1000.0) +
                         k_FadeWatchdogMarginMs);
}

void AudioChannel::cancelFade()
{
    if (m_fadeState == FadeNone) return;
    if (m_voiceId != IAudioBackend::k_InvalidVoice) m_backend->cancelVoiceRamp(m_voiceId);
    finishFade(false);
}

void AudioChannel::updateVolumeFromEngine(float volume)
{
    const float clamped = std::clamp(volume, 0.0f, dsp::maxFaderGain());
    if (qFuzzyCompare(m_volume, clamped)) return;
    m_volume = clamped;
    emit volumeChanged();
}

void AudioChannel::onEngineRampFinished()
{
    if (m_fadeState == FadeNone) return;
    finishFade(true);
}

void AudioChannel::finishFade(bool completed)
{
    if (m_fadeState == FadeNone) return;
    m_fadeWatchdog.stop();
    const bool pauseNow = completed && m_fadePauseAtEnd;
    if (completed && !qFuzzyCompare(m_volume, m_fadeTarget)) {
        m_volume = m_fadeTarget;
        emit volumeChanged();
    }
    setFadeState(FadeNone);
    emit fadeFinished(completed);
    if (pauseNow) pause();
}

void AudioChannel::dropFade()
{
    if (m_fadeState == FadeNone) return;
    m_fadeWatchdog.stop();
    setFadeState(FadeNone);
    emit fadeFinished(false);
}

void AudioChannel::setFadeState(FadeState state)
{
    if (m_fadeState == state) return;
    m_fadeState = state;
    emit fadeStateChanged();
}

// --- Helpers privados ---

void AudioChannel::pushVoiceParams()
{
    m_backend->setVoicePan(m_voiceId, m_pan);
    m_backend->setVoiceLooping(m_voiceId, m_loop);
    m_backend->setVoiceOutput(m_voiceId, m_output);
    m_backend->setVoicePfl(m_voiceId, m_pfl);
    m_backend->setVoiceTrim(m_voiceId, dsp::dbToGain(m_trimDb));
    applyMute();
    applyEffectiveVolume();
}

void AudioChannel::applyMute()
{
    if (m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoiceMute(m_voiceId, !audible());
}

void AudioChannel::applyEffectiveVolume()
{
    if (m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoiceVolume(m_voiceId, m_volume);
}

void AudioChannel::setPlaying(bool playing)
{
    if (m_isPlaying == playing) return;
    m_isPlaying = playing;
    emit isPlayingChanged();
}
