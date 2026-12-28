// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AudioEngine.h"

#include "AudioChannel.h"
#include "MasterBus.h"
#include "TrackLibrary.h"
#include "interfaces/IAudioBackend.h"

#include <QFileInfo>
#include <QLoggingCategory>
#include <QTimer>

#include "dsp/Loudness.h"

#include <algorithm>
#include <cmath>
#include <limits>

Q_LOGGING_CATEGORY(lcAudioEngine, "luma.audio.engine")

AudioEngine::AudioEngine(IAudioBackend* backend, MasterBus* masterBus, TrackLibrary* trackLibrary,
                         QObject* parent)
    : QObject(parent)
    , m_backend(backend)
    , m_masterBus(masterBus)
    , m_trackLibrary(trackLibrary)
{
    Q_ASSERT_X(m_backend && m_masterBus && m_trackLibrary, "AudioEngine",
               "all dependencies must be injected");

    m_channels.reserve(k_MaxChannelCount);
    for (int i = 0; i < k_MaxChannelCount; ++i) {
        auto* channel = new AudioChannel(i, m_backend, this);
        connect(channel, &AudioChannel::errorOccurred, this, &AudioEngine::errorOccurred);
        connect(channel, &AudioChannel::soloChanged, this, &AudioEngine::updateSolo);
        connect(channel, &AudioChannel::filePathChanged, this,
                [this, channel]() { applyLoudness(channel); });
        m_channels.append(channel);
    }
    for (int i = 0; i < m_channelCount; ++i) m_channelOrder.append(i);

    connect(m_backend, &IAudioBackend::vuLevelReady, this, &AudioEngine::onBackendVuLevel,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voicePositionReady, this,
            &AudioEngine::onBackendVoicePosition, Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceFinished, this, &AudioEngine::onBackendVoiceFinished,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceVolumeReady, this, &AudioEngine::onBackendVoiceVolume,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceRampFinished, this,
            &AudioEngine::onBackendVoiceRampFinished, Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceReady, this, &AudioEngine::onBackendVoiceReady,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceFailed, this, &AudioEngine::onBackendVoiceFailed,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::voiceLoadProgress, this,
            &AudioEngine::onBackendVoiceLoadProgress, Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::preloadFinished, this,
            &AudioEngine::onBackendPreloadFinished, Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::errorOccurred, this, &AudioEngine::errorOccurred,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::limiterReductionReady, m_masterBus,
            &MasterBus::updateLimiterReduction, Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::channelBusVuReady, m_masterBus, &MasterBus::updateMasterVu,
            Qt::QueuedConnection);
    connect(m_backend, &IAudioBackend::masterLoudnessReady, m_masterBus,
            &MasterBus::updateShortTermLoudness, Qt::QueuedConnection);
    connect(
        m_backend, &IAudioBackend::voiceArmedStartFired, this,
        [this](int voiceId) {
            if (AudioChannel* ch = channelForVoice(voiceId)) ch->onArmedStartFired();
        },
        Qt::QueuedConnection);
    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(1000);
    connect(m_statusTimer, &QTimer::timeout, this, &AudioEngine::refreshAudioStatus);
    m_statusTimer->start();
    refreshAudioStatus();
    connect(m_backend, &IAudioBackend::voiceFinished, this, [this](int voiceId) {
        if (voiceId == m_previewVoice) stopPreview();
    });
    connect(m_trackLibrary, &TrackLibrary::normalizeChanged, this, &AudioEngine::applyLoudnessFor);
    connect(m_trackLibrary, &TrackLibrary::loudnessChanged, this, &AudioEngine::applyLoudnessFor);
}

AudioEngine::~AudioEngine() = default;

// --- Propiedades expuestas ---

MasterBus* AudioEngine::masterBus() const { return m_masterBus; }
TrackLibrary* AudioEngine::trackLibrary() const { return m_trackLibrary; }

QQmlListProperty<AudioChannel> AudioEngine::channels()
{
    return { this, this, &AudioEngine::channelListCount, &AudioEngine::channelAtIndex };
}

AudioChannel* AudioEngine::channelAt(int id) const
{
    return isValidChannel(id) ? m_channels.at(id) : nullptr;
}

int AudioEngine::channelCount() const { return m_channelCount; }

void AudioEngine::setChannelCount(int count)
{
    const int n = std::clamp(count, k_MinChannelCount, k_MaxChannelCount);
    if (n == m_channelCount) return;

    if (n < m_channelCount) {
        for (int i = n; i < m_channelCount; ++i) {
            AudioChannel* ch = m_channels.at(i);
            ch->unbindTrack();
            ch->reset();
            ch->setName(AudioChannel::defaultName(i));
            ch->setColor(AudioChannel::defaultColor());
        }
    }

    m_channelCount = n;
    normalizeChannelOrder();
    updateSolo();
    emit channelCountChanged();
    emit channelsChanged();
}

void AudioEngine::normalizeChannelOrder()
{
    QList<int> filtered;
    for (const int id : m_channelOrder)
        if (id >= 0 && id < m_channelCount && !filtered.contains(id)) filtered.append(id);
    for (int id = 0; id < m_channelCount; ++id)
        if (!filtered.contains(id)) filtered.append(id);
    m_channelOrder = filtered;
}

// --- Control de canales ---

void AudioEngine::playChannel(int id)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->play();
}

void AudioEngine::stopChannel(int id)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->stop();
}

void AudioEngine::pauseChannel(int id)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->pause();
}

void AudioEngine::setVolume(int id, float volume)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->setVolume(volume);
}

void AudioEngine::setPan(int id, float pan)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->setPan(pan);
}

bool AudioEngine::bindTrack(int channelId, const QString& filePath)
{
    if (!isValidChannel(channelId)) return false;
    return m_channels.at(channelId)->bindTrack(filePath);
}

bool AudioEngine::bindTrackFromUrl(int channelId, const QUrl& url)
{
    if (!url.isLocalFile()) {
        emit errorOccurred(tr("Only local files are supported: %1").arg(url.toString()));
        return false;
    }

    const QString filePath = url.toLocalFile();
    if (!bindTrack(channelId, filePath)) return false;

    m_trackLibrary->addFile(filePath);
    return true;
}

void AudioEngine::unbindChannel(int id)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->unbindTrack();
}

void AudioEngine::resetChannelColor(int id)
{
    if (!isValidChannel(id)) return;
    m_channels.at(id)->setColor(AudioChannel::defaultColor());
}

QVariantList AudioEngine::channelOrder() const
{
    QVariantList list;
    list.reserve(m_channelOrder.size());
    for (const int id : m_channelOrder) list.append(id);
    return list;
}

void AudioEngine::setChannelOrder(const QVariantList& order)
{
    if (order.size() != m_channelCount) return;

    QList<int> parsed;
    QList<bool> seen(m_channelCount, false);
    for (const QVariant& v : order) {
        bool ok = false;
        const int id = v.toInt(&ok);
        if (!ok || id < 0 || id >= m_channelCount || seen.at(id)) return;
        seen[id] = true;
        parsed.append(id);
    }
    m_channelOrder = parsed;
}

bool AudioEngine::gridMode() const { return m_gridMode; }

void AudioEngine::setGridMode(bool gridMode)
{
    if (m_gridMode == gridMode) return;
    m_gridMode = gridMode;
    emit gridModeChanged();
}

// --- Control global ---

void AudioEngine::panic()
{
    qCWarning(lcAudioEngine) << "PANIC: stopping all playback immediately";
    emit panicRequested();
    m_backend->panic();
    stopAll();
}

bool AudioEngine::warming() const { return m_warming; }

void AudioEngine::warmTrackCache()
{
    // Decodifica todas las pistas del proyecto en segundo plano; la interfaz
    // sigue respondiendo y `warming` indica cuándo termina.
    const QStringList paths = m_trackLibrary->trackPaths();
    for (const QString& path : paths) {
        if (m_warmPending.contains(path)) continue;
        m_warmPending.insert(path);
        m_backend->preloadDecode(path);
    }
    const bool warming = !m_warmPending.isEmpty();
    if (warming != m_warming) {
        m_warming = warming;
        emit warmingChanged();
    }
}

void AudioEngine::onBackendPreloadFinished(const QString& filePath, bool ok)
{
    Q_UNUSED(ok)
    if (!m_warmPending.remove(filePath)) return;
    if (m_warmPending.isEmpty() && m_warming) {
        m_warming = false;
        qCInfo(lcAudioEngine) << "decode cache warmed";
        emit warmingChanged();
    }
}

void AudioEngine::stopAll()
{
    for (AudioChannel* ch : m_channels) {
        ch->stop();
        ch->updateVuLevel(0.0f, 0.0f);
    }
    m_masterBus->updateMasterVu(0.0f, 0.0f);
}

// --- Routing de señales del backend (hilo principal, ya encolado) ---

void AudioEngine::onBackendVuLevel(int voiceId, float left, float right)
{
    for (AudioChannel* ch : m_channels) {
        if (ch->voiceId() != voiceId) continue;
        ch->updateVuLevel(left, right);
        emit vuLevelChanged(ch->id(), left, right);
        return;
    }
}

void AudioEngine::onBackendVoicePosition(int voiceId, float position)
{
    for (AudioChannel* ch : m_channels) {
        if (ch->voiceId() != voiceId) continue;
        ch->updateProgress(position);
        return;
    }
}

void AudioEngine::onBackendVoiceFinished(int voiceId)
{
    for (AudioChannel* ch : m_channels) {
        if (ch->voiceId() == voiceId) {
            ch->stop();
            return;
        }
    }
}

void AudioEngine::onBackendVoiceVolume(int voiceId, float volume)
{
    if (AudioChannel* ch = channelForVoice(voiceId)) ch->updateVolumeFromEngine(volume);
}

void AudioEngine::onBackendVoiceRampFinished(int voiceId)
{
    if (AudioChannel* ch = channelForVoice(voiceId)) ch->onEngineRampFinished();
}

void AudioEngine::onBackendVoiceReady(int voiceId)
{
    AudioChannel* ch = channelForVoice(voiceId);
    if (!ch) return;
    ch->onVoiceReady();
    // La sonoridad se mide al decodificar; se guarda en la biblioteca para no
    // tener que volver a medirla al abrir el proyecto.
    const double lufs = m_backend->voiceLoudness(voiceId);
    if (!std::isnan(lufs)) m_trackLibrary->setLoudness(ch->filePath(), lufs);
    applyLoudness(ch);
}

// --- Estado del audio ---

void AudioEngine::refreshAudioStatus()
{
    const AudioStreamStatus s = m_backend->streamStatus();
    if (s.running == m_status.running && s.deviceName == m_status.deviceName &&
        s.sampleRate == m_status.sampleRate && s.latencyMs == m_status.latencyMs &&
        s.glitches == m_status.glitches)
        return;
    m_status = s;
    emit audioStatusChanged();
}

bool AudioEngine::audioRunning() const { return m_status.running; }
QString AudioEngine::audioDevice() const { return m_status.deviceName; }
double AudioEngine::sampleRate() const { return m_status.sampleRate; }
double AudioEngine::latencyMs() const { return m_status.latencyMs; }
int AudioEngine::glitches() const { return static_cast<int>(m_status.glitches); }

// --- Preescucha ---

bool AudioEngine::previewTrack(const QString& filePath)
{
    stopPreview();
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) return false;
    m_previewVoice = m_backend->loadSourceAsync(filePath);
    if (m_previewVoice == IAudioBackend::k_InvalidVoice) return false;
    m_backend->setVoiceMute(m_previewVoice, true); // fuera de la salida principal
    m_backend->setVoicePfl(m_previewVoice, true);  // antes del mute: llega a la AUX
    m_backend->setVoiceVolume(m_previewVoice, 1.0f);
    m_backend->playVoice(m_previewVoice, true);
    m_previewPath = filePath;
    emit previewChanged();
    return true;
}

void AudioEngine::stopPreview()
{
    if (m_previewVoice == IAudioBackend::k_InvalidVoice) return;
    m_backend->releaseSource(m_previewVoice);
    m_previewVoice = IAudioBackend::k_InvalidVoice;
    m_previewPath.clear();
    emit previewChanged();
}

QString AudioEngine::previewPath() const { return m_previewPath; }

QList<int> AudioEngine::visibleOrder() const { return m_channelOrder; }

// --- Solo ---

bool AudioEngine::anySolo() const { return m_anySolo; }

void AudioEngine::updateSolo()
{
    bool any = false;
    for (int i = 0; i < m_channelCount; ++i) any = any || m_channels.at(i)->solo();
    for (int i = 0; i < m_channels.size(); ++i) {
        AudioChannel* ch = m_channels.at(i);
        ch->setSoloSilenced(any && !ch->solo());
    }
    if (any == m_anySolo) return;
    m_anySolo = any;
    emit anySoloChanged();
}

// --- Normalización de sonoridad ---

double AudioEngine::loudnessTarget() const { return m_loudnessTarget; }

void AudioEngine::setPanLaw(int law)
{
    law = law == IAudioBackend::PanBalance ? IAudioBackend::PanBalance
                                           : IAudioBackend::PanConstantPower;
    m_backend->setPanLaw(law);
    if (law == m_panLaw) return;
    m_panLaw = law;
    emit panLawChanged();
}

void AudioEngine::setLoudnessTarget(double lufs)
{
    const double clamped = std::clamp(lufs, -36.0, -6.0);
    if (qFuzzyCompare(m_loudnessTarget, clamped)) return;
    m_loudnessTarget = clamped;
    for (AudioChannel* ch : std::as_const(m_channels)) applyLoudness(ch);
    emit loudnessTargetChanged();
}

float AudioEngine::trimFor(const QString& filePath) const
{
    if (filePath.isEmpty() || !m_trackLibrary->normalizeOf(filePath)) return 0.0f;
    const double lufs = m_trackLibrary->loudnessOf(filePath);
    if (std::isnan(lufs) || lufs <= dsp::k_LoudnessFloorLufs) return 0.0f;
    return std::clamp(static_cast<float>(m_loudnessTarget - lufs), k_MaxTrimCutDb,
                      k_MaxTrimBoostDb);
}

void AudioEngine::applyLoudness(AudioChannel* channel)
{
    if (!channel) return;
    const QString path = channel->filePath();
    channel->setLoudness(path.isEmpty() ? std::numeric_limits<double>::quiet_NaN()
                                        : m_trackLibrary->loudnessOf(path),
                         trimFor(path));
}

void AudioEngine::applyLoudnessFor(const QString& filePath)
{
    for (AudioChannel* ch : std::as_const(m_channels))
        if (ch->filePath() == filePath) applyLoudness(ch);
}

void AudioEngine::onBackendVoiceFailed(int voiceId, const QString& error)
{
    if (AudioChannel* ch = channelForVoice(voiceId)) ch->onVoiceFailed(error);
}

void AudioEngine::onBackendVoiceLoadProgress(int voiceId, float progress)
{
    if (AudioChannel* ch = channelForVoice(voiceId)) ch->onVoiceLoadProgress(progress);
}

// --- Helpers privados ---

AudioChannel* AudioEngine::channelForVoice(int voiceId) const
{
    if (voiceId == IAudioBackend::k_InvalidVoice) return nullptr;
    for (AudioChannel* ch : m_channels)
        if (ch->voiceId() == voiceId) return ch;
    return nullptr;
}

bool AudioEngine::isValidChannel(int id) const { return id >= 0 && id < m_channelCount; }

// --- QQmlListProperty (solo lectura) ---

qsizetype AudioEngine::channelListCount(QQmlListProperty<AudioChannel>* list)
{
    return static_cast<AudioEngine*>(list->data)->m_channelCount;
}

AudioChannel* AudioEngine::channelAtIndex(QQmlListProperty<AudioChannel>* list, qsizetype i)
{
    return static_cast<AudioEngine*>(list->data)->m_channels.at(i);
}
