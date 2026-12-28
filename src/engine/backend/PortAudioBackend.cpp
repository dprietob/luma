// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "PortAudioBackend.h"

#include "dsp/Decibels.h"
#include "dsp/FadeCurves.h"
#include "dsp/VoiceEffects.h"

#include <QLoggingCategory>
#include <QTimer>
#include <QVarLengthArray>

#include <algorithm>
#include <chrono>
#if defined(__SSE__) || defined(__x86_64__)
#include <xmmintrin.h>
#endif
#include <cmath>
#include <cstring>

#include <dlfcn.h>

Q_LOGGING_CATEGORY(lcPortAudio, "luma.audio.backend.portaudio")

namespace {
constexpr auto k_Relaxed = std::memory_order_relaxed;

// Activa flush-to-zero y denormals-are-zero mientras se renderiza: las colas
// de la reverb decaen a valores diminutos (denormales) que en x86
// son decenas de veces más lentos de calcular. Se restaura al salir porque los
// tests llaman a renderRoute() desde el hilo principal.
struct DenormalGuard
{
#if defined(__SSE__) || defined(__x86_64__)
    DenormalGuard()
        : m_saved(_mm_getcsr())
    {
        _mm_setcsr(m_saved | 0x8040u);
    }
    ~DenormalGuard() { _mm_setcsr(m_saved); }
    DenormalGuard(const DenormalGuard&) = delete;
    DenormalGuard& operator=(const DenormalGuard&) = delete;

private:
    unsigned int m_saved;
#endif
};
constexpr double k_Pi = 3.14159265358979323846;
constexpr float k_Sqrt2 = 1.41421356f;
}

PortAudioBackend::PortAudioBackend(QObject* parent)
    : IAudioBackend(parent)
{
    static_assert(k_MaxBuses == 8, "m_busRoute / m_busPair / m_bus have 8 entries");
    for (RouteState& route : m_route) {
        route.scratch.resize(static_cast<size_t>(k_MaxBlockFrames) * k_Channels);
        route.feed.resize(static_cast<size_t>(k_FramesPerBuffer) * k_Channels);
        route.pflBus.resize(static_cast<size_t>(k_MaxBlockFrames) * k_Channels);
        route.busMix.resize(static_cast<size_t>(k_MaxBuses) * k_MaxBlockFrames * k_Channels);
    }
    // Por defecto, como en Luma 1.x: MAIN en 1-2 del principal y AUX en 1-2
    // del segundo dispositivo (sin él, lo de AUX suena por MAIN).
    for (int b = 0; b < k_MaxBuses; ++b) {
        m_busRoute[b].store(b == 0 ? 0 : (b == 1 ? 1 : -1), k_Relaxed);
        m_busPair[b].store(0, k_Relaxed);
        m_bus[b].limiter.prepare(k_SampleRate);
        m_bus[b].master.reset(m_channelMasterVolume.load(k_Relaxed));
        m_bus[b].loudness.setSampleRate(k_SampleRate);
    }
    m_routeChannels[0].store(k_Channels, k_Relaxed);
    m_routeChannels[1].store(k_Channels, k_Relaxed);
    m_routeOpen[0].store(true, k_Relaxed); // la ruta 0 siempre existe
    m_routeOpen[1].store(false, k_Relaxed);
    m_rtList.store(new VoiceList(), std::memory_order_seq_cst);
    m_decoder = new DecodeService(this);
    m_clock.start();

    m_vuTimer = new QTimer(this);
    m_vuTimer->setInterval(k_VuIntervalMs);
    connect(m_vuTimer, &QTimer::timeout, this, &PortAudioBackend::onVuTimerTick);
}

PortAudioBackend::~PortAudioBackend()
{
    shutdown();
    m_decoder->waitForIdle();
    // Sin streams abiertos ningún hilo de audio puede estar leyendo la lista.
    delete m_rtList.exchange(nullptr, std::memory_order_seq_cst);
    for (Retired& retired : m_retired) delete retired.list;
    m_retired.clear();
    QMutexLocker lock(&m_voiceMutex);
    m_voices.clear();
}

bool PortAudioBackend::initialize()
{
    if (m_initialized) return true;

    setJackClientName();
    const PaError err = Pa_Initialize();
    if (err != paNoError) {
        qCCritical(lcPortAudio) << "Pa_Initialize failed:" << Pa_GetErrorText(err);
        emit errorOccurred(
            tr("Could not initialize audio: %1").arg(QString::fromUtf8(Pa_GetErrorText(err))));
        return false;
    }
    m_paReady = true;

    reconfigureStreams();
    if (!m_streamMain) {
        Pa_Terminate();
        m_paReady = false;
        return false;
    }

    m_vuTimer->start();
    m_initialized = true;
    return true;
}

bool PortAudioBackend::hostApiAllowed(PaHostApiIndex api) const
{
    if (m_hostApi.isEmpty()) return true;
    const PaHostApiInfo* info = Pa_GetHostApiInfo(api);
    return info && QString::fromUtf8(info->name) == m_hostApi;
}

PaDeviceIndex PortAudioBackend::preferredDefaultDevice() const
{
    // Sistema elegido: su dispositivo por defecto (o el primero con salidas).
    if (!m_hostApi.isEmpty()) {
        for (PaHostApiIndex a = 0; a < Pa_GetHostApiCount(); ++a) {
            if (!hostApiAllowed(a)) continue;
            const PaHostApiInfo* info = Pa_GetHostApiInfo(a);
            if (info->defaultOutputDevice != paNoDevice) return info->defaultOutputDevice;
            for (int i = 0; i < info->deviceCount; ++i) {
                const PaDeviceIndex dev = Pa_HostApiDeviceIndexToDeviceIndex(a, i);
                const PaDeviceInfo* di = Pa_GetDeviceInfo(dev);
                if (di && di->maxOutputChannels > 0) return dev;
            }
        }
        return paNoDevice;
    }
    // Automático: JACK (o PipeWire a través de pipewire-jack) si hay servidor;
    // si no, el dispositivo por defecto (ALSA).
    const PaHostApiIndex jackApi = Pa_HostApiTypeIdToHostApiIndex(paJACK);
    if (jackApi >= 0) {
        if (const PaHostApiInfo* info = Pa_GetHostApiInfo(jackApi))
            if (info->defaultOutputDevice != paNoDevice) return info->defaultOutputDevice;
    }
    return Pa_GetDefaultOutputDevice();
}

PaDeviceIndex PortAudioBackend::resolveDevice(int requestedIndex) const
{
    if (requestedIndex >= 0 && requestedIndex < Pa_GetDeviceCount()) {
        const PaDeviceInfo* di = Pa_GetDeviceInfo(requestedIndex);
        if (di && di->maxOutputChannels > 0 && hostApiAllowed(di->hostApi)) return requestedIndex;
    }
    return preferredDefaultDevice();
}

void PortAudioBackend::setJackClientName()
{
    // El cliente aparece como «Luma» en JACK/PipeWire (qpwgraph, Carla…).
    // Se busca en tiempo de ejecución: PortAudio puede estar compilado sin JACK.
    using SetName = PaError (*)(const char*);
    if (auto fn = reinterpret_cast<SetName>(dlsym(RTLD_DEFAULT, "PaJack_SetClientName")))
        fn("Luma");
}

int PortAudioBackend::wantedChannels(int route) const
{
    int channels = k_Channels;
    for (int b = 0; b < k_MaxBuses; ++b) {
        const int r = b == 0 ? 0 : m_busRoute[b].load(k_Relaxed);
        if (r == route) channels = std::max(channels, 2 * m_busPair[b].load(k_Relaxed) + 2);
    }
    return std::min(channels, k_MaxRouteChannels);
}

void PortAudioBackend::prepareBuses(int route, double sampleRate)
{
    for (int b = 0; b < k_MaxBuses; ++b) {
        const int r = b == 0 ? 0 : m_busRoute[b].load(k_Relaxed);
        if (r != route) continue;
        m_bus[b].limiter.prepare(static_cast<int>(sampleRate));
        m_bus[b].master.reset(m_channelMasterVolume.load(k_Relaxed));
        m_bus[b].loudness.setSampleRate(sampleRate);
    }
}

int PortAudioBackend::routeChannels(int route) const
{
    return m_routeChannels[route == 1 ? 1 : 0].load(k_Relaxed);
}

void PortAudioBackend::setRouteChannelsForTest(int route, int channels)
{
    const int r = route == 1 ? 1 : 0;
    m_routeChannels[r].store(std::clamp(channels, 2, k_MaxRouteChannels), k_Relaxed);
    m_routeOpen[r].store(true, std::memory_order_release);
}

int PortAudioBackend::liveBusRoute(int bus) const
{
    if (bus <= 0 || bus >= k_MaxBuses) return 0;
    const int r = m_busRoute[bus].load(k_Relaxed);
    if (r < 0 || !m_routeOpen[r].load(std::memory_order_acquire)) return -1;
    return 2 * m_busPair[bus].load(k_Relaxed) + 2 <= m_routeChannels[r].load(k_Relaxed) ? r : -1;
}

int PortAudioBackend::effectiveBus(const Voice& voice) const
{
    const int b = voice.output.load(k_Relaxed);
    if (b <= 0 || b >= k_MaxBuses) return 0;
    return liveBusRoute(b) >= 0 ? b : 0;
}

bool PortAudioBackend::openStreamOn(PaDeviceIndex dev, PaStream** stream, void* userData,
                                    double* outSampleRate)
{
    if (dev == paNoDevice) {
        qCWarning(lcPortAudio) << "no output device available";
        emit errorOccurred(tr("No audio output device available."));
        return false;
    }
    const PaDeviceInfo* di = Pa_GetDeviceInfo(dev);
    if (!di) return false;

    const auto* ctx = static_cast<const StreamContext*>(userData);
    const int routeIndex = ctx->aux ? 1 : 0;
    const int channels = std::clamp(wantedChannels(routeIndex), k_Channels,
                                    std::max(k_Channels, di->maxOutputChannels));
    PaStreamParameters out {};
    out.device = dev;
    out.channelCount = channels;
    out.sampleFormat = paFloat32;
    out.suggestedLatency = di->defaultLowOutputLatency;
    out.hostApiSpecificStreamInfo = nullptr;

    const unsigned long frames =
        m_bufferFrames > 0 ? static_cast<unsigned long>(m_bufferFrames) : k_FramesPerBuffer;
    PaError err = Pa_OpenStream(stream, nullptr, &out, k_SampleRate, frames, paClipOff,
                                &PortAudioBackend::paCallback, userData);
    if (err != paNoError) {
        qCWarning(lcPortAudio) << "Pa_OpenStream failed on device" << dev << ":"
                               << Pa_GetErrorText(err);
        emit errorOccurred(
            tr("Could not open audio stream: %1").arg(QString::fromUtf8(Pa_GetErrorText(err))));
        *stream = nullptr;
        return false;
    }

    double rate = static_cast<double>(k_SampleRate);
    double latency = 0.0;
    if (const PaStreamInfo* si = Pa_GetStreamInfo(*stream)) {
        if (si->sampleRate > 0.0) rate = si->sampleRate;
        latency = si->outputLatency;
    }
    if (outSampleRate) *outSampleRate = rate;
    if (!ctx->aux) m_outputLatencyMs = latency * 1000.0;

    // El estado de los buses de la ruta se prepara antes de arrancar: después
    // solo lo toca su propio callback.
    m_routeChannels[routeIndex].store(channels, k_Relaxed);
    m_routeOpen[routeIndex].store(true, std::memory_order_release);
    prepareBuses(routeIndex, rate);

    err = Pa_StartStream(*stream);
    if (err != paNoError) {
        qCWarning(lcPortAudio) << "Pa_StartStream failed on device" << dev << ":"
                               << Pa_GetErrorText(err);
        emit errorOccurred(
            tr("Could not start audio stream: %1").arg(QString::fromUtf8(Pa_GetErrorText(err))));
        Pa_CloseStream(*stream);
        *stream = nullptr;
        return false;
    }
    const PaHostApiInfo* hi = Pa_GetHostApiInfo(di->hostApi);
    qCInfo(lcPortAudio) << "output stream on:" << di->name << "via" << (hi ? hi->name : "?") << "at"
                        << rate << "Hz," << channels << "channels," << frames << "frames";
    return true;
}

void PortAudioBackend::closeStream(PaStream** stream)
{
    if (*stream) {
        Pa_StopStream(*stream);
        Pa_CloseStream(*stream);
        *stream = nullptr;
    }
}

void PortAudioBackend::reconfigureStreams()
{
    if (!m_paReady) return;

    const PaDeviceIndex mainDev = resolveDevice(m_reqMainIndex);
    if (mainDev != m_mainDeviceIndex || !m_streamMain ||
        m_routeChannels[0].load(k_Relaxed) != expectedChannels(mainDev, 0)) {
        closeStream(&m_streamMain);
        m_mainDeviceIndex = openStreamOn(mainDev, &m_streamMain, &m_mainCtx, &m_outputSampleRate)
                                ? mainDev
                                : paNoDevice;
    }

    const PaDeviceIndex auxDev = resolveDevice(m_reqAuxIndex);
    const bool wantAux = m_reqAuxIndex >= 0 && auxDev != paNoDevice && auxDev != m_mainDeviceIndex;
    if (wantAux) {
        if (auxDev != m_auxDeviceIndex || !m_streamAux ||
            m_routeChannels[1].load(k_Relaxed) != expectedChannels(auxDev, 1)) {
            closeStream(&m_streamAux);
            m_auxDeviceIndex = openStreamOn(auxDev, &m_streamAux, &m_auxCtx, &m_auxSampleRate)
                                   ? auxDev
                                   : paNoDevice;
            if (m_streamAux && m_auxSampleRate != m_outputSampleRate)
                qCWarning(lcPortAudio) << "AUX output runs at" << m_auxSampleRate
                                       << "Hz but main output at" << m_outputSampleRate
                                       << "Hz; AUX effects and fades are timed for the main rate";
        }
    } else {
        closeStream(&m_streamAux);
        m_auxDeviceIndex = paNoDevice;
    }
    m_auxStreamActive.store(m_streamAux != nullptr, std::memory_order_release);
    m_routeOpen[1].store(m_streamAux != nullptr, std::memory_order_release);
    for (int r = 0; r < 2; ++r) {
        m_healthStalledTicks[r] = 0;
        m_healthReported[r] = false;
        m_healthEpoch[r] = m_routeSync[r].epoch.load(k_Relaxed);
    }
}

void PortAudioBackend::refreshDevices()
{
    if (!m_paReady) {
        if (Pa_Initialize() == paNoError) m_paReady = true;
        return;
    }

    const bool wasRunning = m_initialized;
    m_vuTimer->stop();
    closeStream(&m_streamMain);
    closeStream(&m_streamAux);
    m_auxStreamActive.store(false, std::memory_order_release);
    m_mainDeviceIndex = paNoDevice;
    m_auxDeviceIndex = paNoDevice;

    Pa_Terminate();
    setJackClientName();
    if (Pa_Initialize() != paNoError) {
        m_paReady = false;
        m_initialized = false;
        return;
    }

    // Los índices cambian al reiniciar PortAudio: los guardados ya no valen.
    // AudioDeviceManager vuelve a fijar las salidas por nombre justo después.
    m_reqMainIndex = -1;
    m_reqAuxIndex = -1;
    reconfigureStreams();
    m_initialized = m_streamMain != nullptr;
    if (m_initialized && wasRunning) m_vuTimer->start();
}

QList<AudioDeviceInfo> PortAudioBackend::outputDevices() const
{
    QList<AudioDeviceInfo> devices;
    if (!m_paReady) return devices;

    const PaDeviceIndex count = Pa_GetDeviceCount();
    for (PaDeviceIndex i = 0; i < count; ++i) {
        const PaDeviceInfo* di = Pa_GetDeviceInfo(i);
        if (!di || di->maxOutputChannels <= 0 || !hostApiAllowed(di->hostApi)) continue;
        const PaHostApiInfo* hi = Pa_GetHostApiInfo(di->hostApi);
        const QString name = hi ? QStringLiteral("%1 — %2").arg(QString::fromUtf8(di->name),
                                                                QString::fromUtf8(hi->name))
                                : QString::fromUtf8(di->name);
        devices.append(
            { i, name, di->maxOutputChannels, hi ? QString::fromUtf8(hi->name) : QString() });
    }
    return devices;
}

void PortAudioBackend::setOutputDevices(int mainIndex, int auxIndex)
{
    m_reqMainIndex = mainIndex;
    m_reqAuxIndex = auxIndex;
    if (m_initialized) reconfigureStreams();
}

int PortAudioBackend::expectedChannels(PaDeviceIndex dev, int route) const
{
    const PaDeviceInfo* di = dev != paNoDevice ? Pa_GetDeviceInfo(dev) : nullptr;
    return std::clamp(wantedChannels(route), k_Channels,
                      std::max(k_Channels, di ? di->maxOutputChannels : k_Channels));
}

void PortAudioBackend::setOutputRouting(const QList<OutputRoute>& routes)
{
    QList<OutputRoute> wanted;
    for (int b = 0; b < k_MaxBuses; ++b) {
        OutputRoute r = b < routes.size() ? routes.at(b) : OutputRoute {};
        if (b == 0) r.route = 0; // MAIN siempre en el dispositivo principal
        if (b == 1 && b >= routes.size()) r = { 1, 0 };
        r.route = std::clamp(r.route, -1, 1);
        r.pair = std::clamp(r.pair, 0, k_MaxBuses - 1);
        wanted.append(r);
    }
    if (wanted == m_reqRouting) return;
    m_reqRouting = wanted;

    // Un bus que cambia de ruta pasa a otro hilo de audio: con los streams
    // parados nadie toca su estado mientras se prepara.
    const bool running = m_initialized;
    if (running) {
        closeStream(&m_streamMain);
        closeStream(&m_streamAux);
        m_auxStreamActive.store(false, std::memory_order_release);
        m_routeOpen[1].store(false, std::memory_order_release);
    }
    for (int b = 0; b < k_MaxBuses; ++b) {
        m_busRoute[b].store(wanted.at(b).route, k_Relaxed);
        m_busPair[b].store(wanted.at(b).pair, k_Relaxed);
    }
    if (running) {
        reconfigureStreams();
    } else {
        prepareBuses(0, m_outputSampleRate);
        prepareBuses(1, m_auxSampleRate);
    }
}

void PortAudioBackend::setHostApi(const QString& hostApi)
{
    if (m_hostApi == hostApi) return;
    m_hostApi = hostApi;
    // Los índices pedidos pueden ser de otro sistema: se resuelven de nuevo
    // (AudioDeviceManager vuelve a fijar las salidas por nombre).
    m_reqMainIndex = -1;
    m_reqAuxIndex = -1;
    if (m_initialized) reconfigureStreams();
}

QStringList PortAudioBackend::hostApis() const
{
    QStringList apis;
    if (!m_paReady) return apis;
    for (PaHostApiIndex a = 0; a < Pa_GetHostApiCount(); ++a) {
        const PaHostApiInfo* info = Pa_GetHostApiInfo(a);
        if (!info) continue;
        bool hasOutput = false;
        for (int i = 0; i < info->deviceCount && !hasOutput; ++i) {
            const PaDeviceInfo* di = Pa_GetDeviceInfo(Pa_HostApiDeviceIndexToDeviceIndex(a, i));
            hasOutput = di && di->maxOutputChannels > 0;
        }
        if (hasOutput) apis.append(QString::fromUtf8(info->name));
    }
    return apis;
}

void PortAudioBackend::setBufferFrames(int frames)
{
    frames = frames <= 0 ? 0 : std::clamp(frames, 32, 4096);
    if (frames == m_bufferFrames) return;
    m_bufferFrames = frames;
    if (!m_initialized) return;
    closeStream(&m_streamMain);
    closeStream(&m_streamAux);
    m_auxStreamActive.store(false, std::memory_order_release);
    m_routeOpen[1].store(false, std::memory_order_release);
    m_mainDeviceIndex = paNoDevice;
    m_auxDeviceIndex = paNoDevice;
    reconfigureStreams();
}

void PortAudioBackend::shutdown()
{
    if (!m_paReady) return;
    m_vuTimer->stop();
    closeStream(&m_streamMain);
    closeStream(&m_streamAux);
    m_auxStreamActive.store(false, std::memory_order_release);
    Pa_Terminate();
    m_paReady = false;
    m_initialized = false;
    qCInfo(lcPortAudio) << "audio stream stopped";
}

// --- Voces, lista publicada y liberación diferida (hilo de control) ---

std::shared_ptr<PortAudioBackend::Voice> PortAudioBackend::voiceFor(int voiceId) const
{
    QMutexLocker lock(&m_voiceMutex);
    return m_voices.value(voiceId, nullptr);
}

void PortAudioBackend::sendCommand(Voice& voice, const VoiceCommand& command)
{
    if (voice.commands.push(command)) return;
    if (!voice.queueFullWarned) {
        voice.queueFullWarned = true;
        qCWarning(lcPortAudio) << "command queue full for voice" << voice.id
                               << "(is the audio output running?)";
    }
}

void PortAudioBackend::publishVoiceList(std::shared_ptr<Voice> removed)
{
    auto* list = new VoiceList();
    {
        QMutexLocker lock(&m_voiceMutex);
        list->voices.reserve(static_cast<size_t>(m_voices.size()));
        // Solo las voces con audio: las que aún cargan no son visibles para el
        // hilo de audio hasta que terminan (audio no cambia una vez publicada).
        for (const auto& voice : std::as_const(m_voices))
            if (voice->audio) list->voices.push_back(voice.get());
    }

    Retired retired;
    retired.list = m_rtList.exchange(list, std::memory_order_seq_cst);
    if (removed) retired.voices.push_back(std::move(removed));
    for (int r = 0; r < 2; ++r) {
        retired.epoch[r] = m_routeSync[r].epoch.load(std::memory_order_seq_cst);
        retired.busy[r] = m_routeSync[r].inRender.load(std::memory_order_seq_cst);
    }
    m_retired.push_back(std::move(retired));
    reclaim();
}

void PortAudioBackend::reclaim()
{
    auto it = m_retired.begin();
    while (it != m_retired.end()) {
        bool safe = true;
        for (int r = 0; r < 2; ++r) {
            if (it->busy[r] &&
                m_routeSync[r].epoch.load(std::memory_order_acquire) == it->epoch[r]) {
                safe = false;
                break;
            }
        }
        if (!safe) {
            ++it;
            continue;
        }
        delete it->list;
        it = m_retired.erase(it); // libera aquí las voces retiradas y su audio
    }
}

int PortAudioBackend::pendingReclaims() const { return static_cast<int>(m_retired.size()); }

int PortAudioBackend::nextVoiceId() { return m_nextVoiceId++; }

// --- Carga de voces (hilo de control) ---

void PortAudioBackend::setDecodeCacheBytes(qint64 bytes) { m_decoder->setCacheBytes(bytes); }

DecodeService* PortAudioBackend::decodeService() const { return m_decoder; }

std::shared_ptr<PortAudioBackend::Voice> PortAudioBackend::createVoice(const QString& filePath)
{
    auto voice = std::make_shared<Voice>();
    voice->filePath = filePath;
    voice->fx = std::make_unique<VoiceEffects>(static_cast<int>(m_outputSampleRate));
    voice->seenPanic = m_panicSeq.load(k_Relaxed);
    QMutexLocker lock(&m_voiceMutex);
    voice->id = nextVoiceId();
    m_voices.insert(voice->id, voice);
    return voice;
}

void PortAudioBackend::preloadDecode(const QString& filePath)
{
    if (filePath.isEmpty()) return;
    m_decoder->decodeAsync(filePath, static_cast<int>(m_outputSampleRate),
                           [this, filePath](const DecodeService::Audio& audio, const QString&) {
                               emit preloadFinished(filePath, audio != nullptr);
                           });
}

int PortAudioBackend::loadSource(const QString& filePath)
{
    QString error;
    const DecodeService::Audio audio =
        m_decoder->decodeSync(filePath, static_cast<int>(m_outputSampleRate), &error);
    if (!audio) {
        qCWarning(lcPortAudio) << "decode failed for" << filePath << ":" << error;
        return k_InvalidVoice;
    }
    const auto voice = createVoice(filePath);
    voice->audio = audio;
    publishVoiceList();
    qCInfo(lcPortAudio) << "loaded voice" << voice->id << ":" << filePath << "at"
                        << audio->sampleRate << "Hz," << audio->frameCount() << "frames";
    return voice->id;
}

int PortAudioBackend::loadSourceAsync(const QString& filePath)
{
    const auto voice = createVoice(filePath);
    const int id = voice->id;
    m_decoder->decodeAsync(
        filePath, static_cast<int>(m_outputSampleRate),
        [this, id](const DecodeService::Audio& audio, const QString& error) {
            onVoiceDecoded(id, audio, error);
        },
        [this, id](double progress) {
            if (voiceFor(id)) emit voiceLoadProgress(id, static_cast<float>(progress));
        });
    return id;
}

void PortAudioBackend::onVoiceDecoded(int voiceId, const DecodeService::Audio& audio,
                                      const QString& error)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return; // liberada mientras cargaba: el audio queda en caché
    if (!audio) {
        {
            QMutexLocker lock(&m_voiceMutex);
            m_voices.remove(voiceId);
        }
        emit voiceFailed(voiceId, error);
        return;
    }
    voice->audio = audio;
    publishVoiceList();
    qCDebug(lcPortAudio) << "voice" << voiceId << "ready:" << voice->filePath << "at"
                         << audio->sampleRate << "Hz," << audio->frameCount() << "frames";
    emit voiceReady(voiceId);
}

void PortAudioBackend::releaseSource(int voiceId)
{
    std::shared_ptr<Voice> removed;
    {
        QMutexLocker lock(&m_voiceMutex);
        removed = m_voices.take(voiceId);
    }
    m_orphanDeadlines.remove(voiceId);
    if (removed) publishVoiceList(std::move(removed));
}

void PortAudioBackend::fadeOutAndRelease(int voiceId, double seconds)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    if (!voice->audio) {
        releaseSource(voiceId); // aún cargando: no hay nada sonando
        return;
    }
    const double s = std::max(0.0, seconds);
    voice->releaseAfterRamp = true;
    // Plazo de seguridad por si el audio no corre (sin dispositivo).
    m_orphanDeadlines.insert(voiceId, m_clock.elapsed() + static_cast<qint64>(s * 1000.0) + 1000);
    VoiceCommand c;
    c.type = VoiceCommand::Ramp;
    c.value = 0.0f;
    c.amount = s;
    c.curve = 0;
    sendCommand(*voice, c);
}

void PortAudioBackend::releaseExpiredOrphans(const QList<int>& rampDone)
{
    if (m_orphanDeadlines.isEmpty()) return;
    const qint64 now = m_clock.elapsed();
    QList<int> expired;
    for (auto it = m_orphanDeadlines.cbegin(); it != m_orphanDeadlines.cend(); ++it)
        if (rampDone.contains(it.key()) || now >= it.value()) expired.append(it.key());
    for (const int id : expired) releaseSource(id);
}

// --- Órdenes de transporte y volumen ---

void PortAudioBackend::playVoice(int voiceId, bool restart)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    voice->finished.store(false, k_Relaxed);
    VoiceCommand c;
    c.type = VoiceCommand::Play;
    c.restart = restart;
    sendCommand(*voice, c);
}

void PortAudioBackend::stopVoice(int voiceId)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    voice->positionFrames.store(0.0, k_Relaxed);
    VoiceCommand c;
    c.type = VoiceCommand::Stop;
    sendCommand(*voice, c);
}

void PortAudioBackend::pauseVoice(int voiceId)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    VoiceCommand c;
    c.type = VoiceCommand::Pause;
    sendCommand(*voice, c);
}

void PortAudioBackend::setVoiceVolume(int voiceId, float volume)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    const float v = std::clamp(volume, 0.0f, dsp::maxFaderGain());
    voice->currentVolume.store(v, k_Relaxed);
    VoiceCommand c;
    c.type = VoiceCommand::SetVolume;
    c.value = v;
    sendCommand(*voice, c);
}

void PortAudioBackend::rampVoiceVolume(int voiceId, float target, double seconds, int curve)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    voice->rampActive.store(true, k_Relaxed);
    VoiceCommand c;
    c.type = VoiceCommand::Ramp;
    c.value = std::clamp(target, 0.0f, dsp::maxFaderGain());
    c.amount = std::max(0.0, seconds);
    c.curve = curve;
    sendCommand(*voice, c);
}

void PortAudioBackend::cancelVoiceRamp(int voiceId)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    VoiceCommand c;
    c.type = VoiceCommand::CancelRamp;
    sendCommand(*voice, c);
}

void PortAudioBackend::setVoicePlayhead(int voiceId, double seconds)
{
    // En segundos: la voz puede estar aún cargando y no conocer su audio. El
    // hilo de audio lo convierte a frames al aplicarlo.
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    VoiceCommand c;
    c.type = VoiceCommand::Seek;
    c.amount = std::max(0.0, seconds);
    sendCommand(*voice, c);
}

float PortAudioBackend::masterShortTermLufs() const
{
    return m_bus[0].shortTermLufs.load(k_Relaxed);
}

float PortAudioBackend::voiceCurrentVolume(int voiceId) const
{
    const auto voice = voiceFor(voiceId);
    return voice ? voice->currentVolume.load(k_Relaxed) : 0.0f;
}

// --- Parámetros continuos ---

void PortAudioBackend::setVoicePan(int voiceId, float pan)
{
    if (const auto voice = voiceFor(voiceId))
        voice->pan.store(std::clamp(pan, -1.0f, 1.0f), k_Relaxed);
}

void PortAudioBackend::setVoiceLooping(int voiceId, bool looping)
{
    if (const auto voice = voiceFor(voiceId)) voice->looping.store(looping, k_Relaxed);
}

void PortAudioBackend::setVoiceAux(int voiceId, bool aux) { setVoiceOutput(voiceId, aux ? 1 : 0); }

void PortAudioBackend::setVoiceOutput(int voiceId, int output)
{
    if (const auto voice = voiceFor(voiceId))
        voice->output.store(std::clamp(output, 0, k_MaxBuses - 1), k_Relaxed);
}

void PortAudioBackend::setVoiceMute(int voiceId, bool muted)
{
    if (const auto voice = voiceFor(voiceId)) voice->muted.store(muted, k_Relaxed);
}

void PortAudioBackend::setVoicePfl(int voiceId, bool pfl)
{
    if (const auto voice = voiceFor(voiceId)) voice->pfl.store(pfl, k_Relaxed);
}

void PortAudioBackend::setVoiceTrim(int voiceId, float gain)
{
    if (const auto voice = voiceFor(voiceId))
        voice->trim.store(std::clamp(gain, 0.0f, dsp::dbToGain(12.0f)), k_Relaxed);
}

void PortAudioBackend::armVoiceStart(int voiceId, int watchVoiceId, int mode, double seconds)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    VoiceCommand c;
    c.type = VoiceCommand::ArmStart;
    c.watchVoice = watchVoiceId;
    c.curve = mode;
    c.amount = std::max(0.0, seconds);
    sendCommand(*voice, c);
}

void PortAudioBackend::cancelVoiceArm(int voiceId)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    VoiceCommand c;
    c.type = VoiceCommand::CancelArm;
    sendCommand(*voice, c);
}

double PortAudioBackend::voiceLoudness(int voiceId) const
{
    const auto voice = voiceFor(voiceId);
    if (!voice || !voice->audio) return std::numeric_limits<double>::quiet_NaN();
    return voice->audio->loudnessLufs;
}

void PortAudioBackend::setVoiceReverb(int voiceId, bool enabled, float roomSize, float damping,
                                      float mix)
{
    if (const auto voice = voiceFor(voiceId); voice && voice->fx)
        voice->fx->setReverb(enabled, roomSize, damping, mix);
}

void PortAudioBackend::setVoicePitch(int voiceId, bool enabled, float semitones)
{
    if (const auto voice = voiceFor(voiceId); voice && voice->fx)
        voice->fx->setPitch(enabled, semitones);
}

void PortAudioBackend::setVoiceSpeed(int voiceId, bool enabled, float tempo)
{
    const auto voice = voiceFor(voiceId);
    if (!voice) return;
    voice->tempo.store(enabled && tempo > 0.0f ? tempo : 1.0f, k_Relaxed);
    if (voice->fx) voice->fx->setSpeed(enabled, tempo);
}

void PortAudioBackend::setVoiceEq(int voiceId, bool enabled, const QList<float>& gainsDb)
{
    if (const auto voice = voiceFor(voiceId); voice && voice->fx)
        voice->fx->setEq(enabled, gainsDb.constData(), static_cast<int>(gainsDb.size()));
}

void PortAudioBackend::setVoiceFxOrder(int voiceId, const QList<int>& order)
{
    if (const auto voice = voiceFor(voiceId); voice && voice->fx)
        voice->fx->setChainOrder(order.constData(), static_cast<int>(order.size()));
}

void PortAudioBackend::setVoiceRegion(int voiceId, double startFrac, double endFrac)
{
    if (const auto voice = voiceFor(voiceId)) {
        voice->regionStart.store(std::clamp(startFrac, 0.0, 1.0), k_Relaxed);
        voice->regionEnd.store(std::clamp(endFrac, 0.0, 1.0), k_Relaxed);
    }
}

double PortAudioBackend::voiceDurationSeconds(int voiceId) const
{
    const auto voice = voiceFor(voiceId);
    if (!voice || !voice->audio || voice->audio->sampleRate <= 0) return 0.0;
    return static_cast<double>(voice->audio->frameCount()) / voice->audio->sampleRate;
}

QList<float> PortAudioBackend::voiceWaveform(int voiceId, int buckets) const
{
    QList<float> peaks;
    const auto voice = voiceFor(voiceId);
    if (!voice || !voice->audio || buckets <= 0) return peaks;
    // La forma de onda por defecto ya viene calculada del hilo de decodificación.
    if (buckets == DecodedAudio::k_WaveformBuckets && !voice->audio->waveform.empty()) {
        peaks.reserve(buckets);
        for (const float p : voice->audio->waveform) peaks.append(p);
        return peaks;
    }

    const std::vector<float>& s = voice->audio->samples;
    const std::int64_t frames = voice->audio->frameCount();
    if (frames <= 0) return peaks;

    peaks.reserve(buckets);
    for (int b = 0; b < buckets; ++b) {
        const std::int64_t f0 = frames * b / buckets;
        const std::int64_t f1 = std::max(f0 + 1, frames * (b + 1) / buckets);
        float peak = 0.0f;
        for (std::int64_t f = f0; f < f1 && f < frames; ++f)
            peak = std::max(peak, std::max(std::fabs(s[static_cast<size_t>(f) * 2]),
                                           std::fabs(s[static_cast<size_t>(f) * 2 + 1])));
        peaks.append(peak);
    }
    return peaks;
}

void PortAudioBackend::setChannelMasterVolume(float volume)
{
    m_channelMasterVolume.store(std::clamp(volume, 0.0f, dsp::maxFaderGain()), k_Relaxed);
}

void PortAudioBackend::setPanLaw(int law)
{
    m_panLaw.store(law == PanBalance ? PanBalance : PanConstantPower, k_Relaxed);
}

void PortAudioBackend::panic() { m_panicSeq.fetch_add(1, std::memory_order_release); }

// --- Hilo de audio de tiempo real ---
//
// Nada de lo que hay a partir de aquí toma locks, reserva o libera memoria.

int PortAudioBackend::paCallback(const void*, void* output, unsigned long frameCount,
                                 const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags statusFlags,
                                 void* userData)
{
    auto* ctx = static_cast<StreamContext*>(userData);
    PortAudioBackend* self = ctx->backend;
    const auto t0 = std::chrono::steady_clock::now();
    self->renderRoute(static_cast<float*>(output), frameCount, ctx->aux);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    self->recordBlock(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count(),
                      frameCount, ctx->aux ? self->m_auxSampleRate : self->m_outputSampleRate,
                      (statusFlags & paOutputUnderflow) != 0);
    return paContinue;
}

void PortAudioBackend::recordBlock(std::int64_t elapsedNs, unsigned long frameCount,
                                   double sampleRate, bool underflow)
{
    const std::int64_t budgetNs =
        sampleRate > 0.0
            ? static_cast<std::int64_t>(1e9 * static_cast<double>(frameCount) / sampleRate)
            : 0;
    m_statBlocks.fetch_add(1, k_Relaxed);
    m_statBudgetNs.store(budgetNs, k_Relaxed);
    if (budgetNs > 0 && elapsedNs > budgetNs) m_statLateBlocks.fetch_add(1, k_Relaxed);
    if (underflow) m_statUnderflows.fetch_add(1, k_Relaxed);
    std::int64_t prevMax = m_statMaxBlockNs.load(k_Relaxed);
    while (elapsedNs > prevMax &&
           !m_statMaxBlockNs.compare_exchange_weak(prevMax, elapsedNs, k_Relaxed)) {}
}

AudioStreamStatus PortAudioBackend::streamStatus() const
{
    AudioStreamStatus s;
    s.running = m_streamMain != nullptr && m_mainDeviceIndex != paNoDevice;
    if (s.running) {
        if (const PaDeviceInfo* di = Pa_GetDeviceInfo(m_mainDeviceIndex))
            s.deviceName = QString::fromUtf8(di->name);
        s.sampleRate = m_outputSampleRate;
        s.latencyMs = m_outputLatencyMs;
    }
    const RenderStats stats = renderStats();
    s.glitches = stats.lateBlocks + stats.underflows;
    return s;
}

PortAudioBackend::RenderStats PortAudioBackend::renderStats() const
{
    RenderStats s;
    s.blocks = m_statBlocks.load(k_Relaxed);
    s.lateBlocks = m_statLateBlocks.load(k_Relaxed);
    s.underflows = m_statUnderflows.load(k_Relaxed);
    s.maxBlockMs = static_cast<double>(m_statMaxBlockNs.load(k_Relaxed)) / 1e6;
    s.budgetMs = static_cast<double>(m_statBudgetNs.load(k_Relaxed)) / 1e6;
    return s;
}

void PortAudioBackend::renderRoute(float* output, unsigned long frameCount, bool auxRoute)
{
    const DenormalGuard denormals;
    const int r = auxRoute ? 1 : 0;
    const size_t channels = static_cast<size_t>(m_routeChannels[r].load(k_Relaxed));
    RouteSync& sync = m_routeSync[r];
    sync.inRender.store(true, std::memory_order_seq_cst);
    const VoiceList* list = m_rtList.load(std::memory_order_seq_cst);

    if (!list) {
        std::fill(output, output + static_cast<size_t>(frameCount) * channels, 0.0f);
    } else {
        // Bloques de como mucho k_MaxBlockFrames: los buffers de trabajo tienen
        // ese tamaño fijo.
        unsigned long done = 0;
        while (done < frameCount) {
            const unsigned long n = std::min<unsigned long>(
                frameCount - done, static_cast<unsigned long>(k_MaxBlockFrames));
            renderBlock(*list, output + static_cast<size_t>(done) * channels, n, auxRoute);
            done += n;
        }
    }

    sync.epoch.fetch_add(1, std::memory_order_release);
    sync.inRender.store(false, std::memory_order_release);
}

void PortAudioBackend::computePanGains(float volume, float pan, float& left, float& right) const
{
    if (m_panLaw.load(k_Relaxed) == PanBalance) {
        left = volume * (pan <= 0.0f ? 1.0f : 1.0f - pan);
        right = volume * (pan >= 0.0f ? 1.0f : 1.0f + pan);
        return;
    }
    // Potencia constante normalizada a 0 dB en el centro: un canal centrado
    // suena igual que en Luma 1.0 y no pierde potencia al moverse.
    const double theta = (static_cast<double>(pan) + 1.0) * k_Pi / 4.0;
    left = volume * k_Sqrt2 * static_cast<float>(std::cos(theta));
    right = volume * k_Sqrt2 * static_cast<float>(std::sin(theta));
}

void PortAudioBackend::applyCommands(Voice& voice)
{
    const std::int64_t frames = voice.audio ? voice.audio->frameCount() : 0;
    const auto regionStartFrames = [&]() {
        return std::clamp(voice.regionStart.load(k_Relaxed), 0.0, 1.0) *
               static_cast<double>(frames);
    };
    const auto finishRamp = [&](float value) {
        voice.rampRunning = false;
        voice.volume = voice.volumeTarget = value;
        voice.currentVolume.store(value, k_Relaxed);
        voice.rampActive.store(false, k_Relaxed);
    };

    VoiceCommand c;
    while (voice.commands.pop(c)) {
        switch (c.type) {
        case VoiceCommand::Play:
            if (c.restart) voice.readPos = regionStartFrames();
            if (c.restart || !voice.playing) voice.playedSeconds.store(0.0, k_Relaxed);
            voice.playing = true;
            voice.armed = false;
            break;
        case VoiceCommand::Pause: voice.playing = false; break;
        case VoiceCommand::ArmStart:
            voice.armed = true;
            voice.armWatchId = c.watchVoice;
            voice.armMode = c.curve;
            voice.armSeconds = c.amount;
            break;
        case VoiceCommand::CancelArm: voice.armed = false; break;
        case VoiceCommand::Stop:
            voice.playing = false;
            voice.armed = false;
            voice.playedSeconds.store(0.0, k_Relaxed);
            voice.readPos = regionStartFrames();
            voice.positionFrames.store(voice.readPos, k_Relaxed);
            if (voice.rampRunning) finishRamp(voice.volume);
            break;
        case VoiceCommand::Seek:
            voice.readPos = std::clamp(c.amount * (voice.audio ? voice.audio->sampleRate : 0), 0.0,
                                       static_cast<double>(frames));
            voice.positionFrames.store(voice.readPos, k_Relaxed);
            break;
        case VoiceCommand::SetVolume: finishRamp(c.value); break;
        case VoiceCommand::Ramp:
            voice.rampFrom = voice.volume;
            voice.rampTo = c.value;
            voice.rampSeconds = c.amount;
            voice.rampTotalFrames = 0.0; // se calcula con la frecuencia de la ruta
            voice.rampDoneFrames = 0.0;
            voice.rampCurve = c.curve;
            voice.rampRunning = true;
            voice.rampActive.store(true, k_Relaxed);
            break;
        case VoiceCommand::CancelRamp:
            if (voice.rampRunning) {
                finishRamp(voice.volume);
                voice.volumeDirty.store(true, k_Relaxed);
            }
            break;
        }
    }

    const std::uint32_t panic = m_panicSeq.load(std::memory_order_acquire);
    if (voice.seenPanic != panic) {
        voice.seenPanic = panic;
        voice.playing = false;
        voice.armed = false;
        voice.readPos = regionStartFrames();
        if (voice.rampRunning) finishRamp(voice.volume);
    }
}

void PortAudioBackend::renderBlock(const VoiceList& list, float* output, unsigned long frameCount,
                                   bool auxRoute)
{
    const int r = auxRoute ? 1 : 0;
    const int channels = m_routeChannels[r].load(k_Relaxed);
    const size_t stereoCount = static_cast<size_t>(frameCount) * k_Channels;
    std::fill(output, output + static_cast<size_t>(frameCount) * static_cast<size_t>(channels),
              0.0f);

    RouteState& route = m_route[r];
    const double outRate = auxRoute ? m_auxSampleRate : m_outputSampleRate;
    const size_t busStride = static_cast<size_t>(k_MaxBlockFrames) * k_Channels;

    // Buses que se mezclan en esta ruta: los que tienen aquí su destino y caben
    // en los canales abiertos (MAIN siempre en la ruta 0).
    bool active[k_MaxBuses];
    int pairOf[k_MaxBuses];
    for (int b = 0; b < k_MaxBuses; ++b) {
        const int busRoute = b == 0 ? 0 : m_busRoute[b].load(k_Relaxed);
        pairOf[b] = m_busPair[b].load(k_Relaxed);
        active[b] = busRoute == r && 2 * pairOf[b] + 2 <= channels;
        if (active[b]) {
            float* mix = route.busMix.data() + static_cast<size_t>(b) * busStride;
            std::fill(mix, mix + stereoCount, 0.0f);
        }
    }
    float* pflBus = route.pflBus.data();
    std::fill(pflBus, pflBus + stereoCount, 0.0f);
    bool anyPfl = false;

    // Órdenes primero (también los arranques armados) y luego se resuelven los
    // arranques con las posiciones de todas las voces al principio del bloque.
    for (Voice* voice : list.voices) {
        if (voice->rendering.exchange(true, std::memory_order_acquire)) continue;
        applyCommands(*voice);
        voice->rendering.store(false, std::memory_order_release);
    }
    resolveArmedStarts(list, frameCount, outRate, r);

    for (Voice* voice : list.voices) {
        if (voice->rendering.exchange(true, std::memory_order_acquire)) continue;

        applyCommands(*voice);

        const int bus = effectiveBus(*voice);
        if (!active[bus] || !voice->audio || voice->audio->isEmpty()) {
            voice->rendering.store(false, std::memory_order_release);
            continue;
        }

        if (!voice->playing) {
            voice->playingNow.store(false, k_Relaxed);
            // Una voz parada no avanza: un fundido pendiente se completa ya.
            if (voice->rampRunning) {
                voice->rampRunning = false;
                voice->volume = voice->volumeTarget = voice->rampTo;
                voice->currentVolume.store(voice->volume, k_Relaxed);
                voice->rampActive.store(false, k_Relaxed);
                voice->rampFinished.store(true, std::memory_order_release);
            }
            voice->gainsPrimed = false;
            voice->rendering.store(false, std::memory_order_release);
            continue;
        }

        const unsigned long delay = std::min<unsigned long>(voice->startDelay, frameCount);
        voice->startDelay = 0;
        const bool pfl = voice->pfl.load(k_Relaxed);
        anyPfl = anyPfl || pfl;
        float* mix = route.busMix.data() + static_cast<size_t>(bus) * busStride;
        renderVoice(*voice, mix + delay * k_Channels, frameCount - delay, outRate,
                    route.scratch.data(), route.feed.data(),
                    pfl ? pflBus + delay * k_Channels : nullptr);
        voice->playingNow.store(voice->playing, k_Relaxed);
        voice->rendering.store(false, std::memory_order_release);
    }

    // PFL: va al bus AUX. Si está en esta ruta se mezcla directamente; si está
    // en la otra, se deja en la cola y la otra ruta lo recoge. Sin consumidor
    // la cola se llena y lo nuevo se descarta sin bloquear.
    const int pflRoute = m_busRoute[1].load(k_Relaxed);
    float* auxMix = route.busMix.data() + busStride;
    if (anyPfl) {
        if (pflRoute == r && active[1]) {
            for (size_t i = 0; i < stereoCount; ++i) auxMix[i] += pflBus[i];
        } else if (pflRoute >= 0) {
            for (size_t i = 0; i < stereoCount; ++i)
                if (!m_pflRing.push(pflBus[i])) break;
        }
    }
    if (pflRoute == r && active[1]) {
        float sample = 0.0f;
        for (size_t i = 0; i < stereoCount && m_pflRing.pop(sample); ++i) auxMix[i] += sample;
    }

    // --- Cada bus: master suavizado, medidor, limitador y a su par de canales ---
    const float masterVolume = m_channelMasterVolume.load(k_Relaxed);
    for (int b = 0; b < k_MaxBuses; ++b) {
        if (!active[b]) continue;
        BusState& bus = m_bus[b];
        float* mix = route.busMix.data() + static_cast<size_t>(b) * busStride;
        bus.master.setTarget(masterVolume, k_SmoothingFrames);
        float peakLeft = 0.0f;
        float peakRight = 0.0f;
        for (unsigned long i = 0; i < frameCount; ++i) {
            const float m = bus.master.next();
            mix[i * 2] *= m;
            mix[i * 2 + 1] *= m;
            peakLeft = std::max(peakLeft, std::fabs(mix[i * 2]));
            peakRight = std::max(peakRight, std::fabs(mix[i * 2 + 1]));
        }
        bus.peakLeft.store(std::max(bus.peakLeft.load(k_Relaxed), peakLeft), k_Relaxed);
        bus.peakRight.store(std::max(bus.peakRight.load(k_Relaxed), peakRight), k_Relaxed);
        if (b == 0) {
            m_channelBusPeakLeft.store(std::max(m_channelBusPeakLeft.load(k_Relaxed), peakLeft),
                                       k_Relaxed);
            m_channelBusPeakRight.store(std::max(m_channelBusPeakRight.load(k_Relaxed), peakRight),
                                        k_Relaxed);
        }

        bus.limiter.process(mix, static_cast<int>(frameCount));
        bus.reductionDb.store(bus.limiter.lastReductionDb(), k_Relaxed);
        if (b == 0) {
            bus.loudness.process(mix, static_cast<int>(frameCount));
            bus.shortTermLufs.store(static_cast<float>(bus.loudness.lufs()), k_Relaxed);
        }

        // Dos buses en el mismo par se suman.
        float* dst = output + 2 * pairOf[b];
        for (unsigned long i = 0; i < frameCount; ++i) {
            dst[i * static_cast<size_t>(channels)] += mix[i * 2];
            dst[i * static_cast<size_t>(channels) + 1] += mix[i * 2 + 1];
        }
    }

    const size_t sampleCount = static_cast<size_t>(frameCount) * static_cast<size_t>(channels);
    for (size_t i = 0; i < sampleCount; ++i) output[i] = std::clamp(output[i], -1.0f, 1.0f);
}

void PortAudioBackend::resolveArmedStarts(const VoiceList& list, unsigned long frameCount,
                                          double outRate, int route)
{
    for (Voice* voice : list.voices) {
        if (!voice->armed || voice->playing || !voice->audio) continue;
        const int bus = effectiveBus(*voice);
        if ((bus == 0 ? 0 : m_busRoute[bus].load(k_Relaxed)) != route)
            continue; // la arranca su ruta
        const Voice* watch = nullptr;
        for (const Voice* other : list.voices)
            if (other->id == voice->armWatchId) {
                watch = other;
                break;
            }
        if (!watch) {
            voice->armed = false; // la voz observada ya no existe
            continue;
        }
        if (!watch->playingNow.load(k_Relaxed)) continue;

        double untilSeconds = 0.0;
        if (voice->armMode == ArmBeforeEnd) {
            const double remaining = watch->remainingSeconds.load(k_Relaxed);
            if (remaining < 0.0) continue; // en bucle: nunca llega al final
            untilSeconds = remaining - voice->armSeconds;
        } else {
            untilSeconds = voice->armSeconds - watch->playedSeconds.load(k_Relaxed);
        }
        // Redondeo a la muestra más cercana (los segundos llegan con error de
        // coma flotante: 3839,9999 debe ser 3840).
        const double untilFrames = std::max(0.0, std::round(untilSeconds * outRate));
        if (untilFrames >= static_cast<double>(frameCount)) continue;

        // Empieza dentro de este bloque, en la muestra que toca.
        voice->armed = false;
        voice->playing = true;
        voice->gainsPrimed = false;
        voice->playedSeconds.store(0.0, k_Relaxed);
        voice->startDelay = static_cast<unsigned long>(untilFrames);
        voice->armedStartFired.store(true, std::memory_order_release);
    }
}

void PortAudioBackend::renderVoice(Voice& voice, float* output, unsigned long block, double outRate,
                                   float* scratch, float* feed, float* pflBus)
{
    const std::shared_ptr<const DecodedAudio>& audio = voice.audio;
    const bool looping = voice.looping.load(k_Relaxed);
    const float pan = voice.pan.load(k_Relaxed);

    const std::int64_t frames = audio->frameCount();
    const float* src = audio->samples.data();
    const double ratio = static_cast<double>(audio->sampleRate) / outRate;

    const double framesD = static_cast<double>(frames);
    const double startPos = std::clamp(voice.regionStart.load(k_Relaxed), 0.0, 1.0) * framesD;
    double endPos = std::clamp(voice.regionEnd.load(k_Relaxed), 0.0, 1.0) * framesD;
    if (endPos <= startPos) endPos = framesD;
    const double regionLen = endPos - startPos;

    double pos = voice.readPos;
    bool ended = false;

    // Con el audio ya remuestreado a la frecuencia de salida, ratio vale 1 y la
    // interpolación lineal solo actúa si la salida cambia de frecuencia.
    const auto readFrames = [&](float* dst, unsigned long want) -> unsigned long {
        unsigned long n = 0;
        for (; n < want; ++n) {
            if (pos >= endPos) {
                if (looping && regionLen > 0.0) {
                    pos = startPos + std::fmod(pos - startPos, regionLen);
                } else {
                    ended = true;
                    break;
                }
            }
            const std::int64_t i0 = static_cast<std::int64_t>(pos);
            const std::int64_t i1 = std::min(i0 + 1, frames - 1);
            const float frac = static_cast<float>(pos - static_cast<double>(i0));
            dst[n * 2] = src[i0 * 2] + (src[i1 * 2] - src[i0 * 2]) * frac;
            dst[n * 2 + 1] = src[i0 * 2 + 1] + (src[i1 * 2 + 1] - src[i0 * 2 + 1]) * frac;
            pos += ratio;
        }
        return n;
    };

    VoiceEffects* fx = voice.fx.get();
    const bool stActive = fx && fx->timeStretchActive();
    unsigned long produced = 0;

    if (stActive) {
        soundtouch::SoundTouch& st = fx->stretcher();
        if (!voice.stActive) {
            st.clear();
            voice.stActive = true;
        }
        fx->syncStretchParams();
        bool flushed = false;
        while (produced < block) {
            const unsigned int got = st.receiveSamples(scratch + produced * 2,
                                                       static_cast<unsigned int>(block - produced));
            produced += got;
            if (produced >= block) break;
            if (ended) {
                if (!flushed) {
                    st.flush();
                    flushed = true;
                    continue;
                }
                break;
            }
            const unsigned long n = readFrames(feed, static_cast<unsigned long>(k_FramesPerBuffer));
            if (n > 0) st.putSamples(feed, static_cast<unsigned int>(n));
        }
    } else {
        if (voice.stActive && fx) {
            fx->stretcher().clear();
            voice.stActive = false;
        }
        produced = readFrames(scratch, block);
    }

    for (unsigned long i = produced * 2; i < block * 2; ++i) scratch[i] = 0.0f;

    if (fx) fx->processChain(scratch, static_cast<int>(block));

    // --- Ganancia: fundido del motor o volumen suavizado ---
    float targetLeft = 0.0f;
    float targetRight = 0.0f;
    const float postTarget = voice.muted.load(k_Relaxed) ? 0.0f : voice.trim.load(k_Relaxed);
    if (!voice.gainsPrimed) {
        computePanGains(voice.volume, pan, targetLeft, targetRight);
        voice.gainLeft.reset(targetLeft);
        voice.gainRight.reset(targetRight);
        voice.postGain.reset(postTarget);
        voice.gainsPrimed = true;
    }

    if (voice.rampRunning) {
        if (voice.rampTotalFrames <= 0.0)
            voice.rampTotalFrames = std::max(1.0, voice.rampSeconds * outRate);
        voice.rampDoneFrames =
            std::min(voice.rampTotalFrames, voice.rampDoneFrames + static_cast<double>(block));
        const double t = voice.rampDoneFrames / voice.rampTotalFrames;
        const double shape = fade::sample(voice.rampCurve, t);
        voice.volume =
            std::clamp(static_cast<float>(voice.rampFrom + (voice.rampTo - voice.rampFrom) * shape),
                       0.0f, dsp::maxFaderGain());
        computePanGains(voice.volume, pan, targetLeft, targetRight);
        // Interpolación lineal dentro del bloque entre los puntos de la curva.
        voice.gainLeft.setTarget(targetLeft, static_cast<int>(block));
        voice.gainRight.setTarget(targetRight, static_cast<int>(block));
        if (voice.rampDoneFrames >= voice.rampTotalFrames) {
            voice.rampRunning = false;
            voice.volume = voice.volumeTarget = voice.rampTo;
            voice.rampActive.store(false, k_Relaxed);
            voice.rampFinished.store(true, std::memory_order_release);
        }
        voice.currentVolume.store(voice.volume, k_Relaxed);
    } else {
        voice.volume = voice.volumeTarget;
        computePanGains(voice.volume, pan, targetLeft, targetRight);
        voice.gainLeft.setTarget(targetLeft, k_SmoothingFrames);
        voice.gainRight.setTarget(targetRight, k_SmoothingFrames);
    }

    // PFL: señal antes del fader, del panorama y del mute.
    if (pflBus)
        for (unsigned long i = 0; i < block * 2; ++i) pflBus[i] += scratch[i];

    voice.postGain.setTarget(postTarget, k_SmoothingFrames);
    float peakLeft = 0.0f;
    float peakRight = 0.0f;
    for (unsigned long i = 0; i < block; ++i) {
        const float post = voice.postGain.next();
        const float outLeft = scratch[i * 2] * voice.gainLeft.next() * post;
        const float outRight = scratch[i * 2 + 1] * voice.gainRight.next() * post;
        output[i * 2] += outLeft;
        output[i * 2 + 1] += outRight;
        peakLeft = std::max(peakLeft, std::fabs(outLeft));
        peakRight = std::max(peakRight, std::fabs(outRight));
    }

    voice.readPos = pos;
    voice.positionFrames.store(pos, k_Relaxed);
    voice.playedSeconds.store(
        voice.playedSeconds.load(k_Relaxed) + static_cast<double>(block) / outRate, k_Relaxed);
    {
        // Tiempo real que queda hasta el final de la región (−1 si hay bucle).
        const double tempo = std::max(0.01f, voice.tempo.load(k_Relaxed));
        voice.remainingSeconds.store(
            looping
                ? -1.0
                : std::max(0.0, (endPos - pos) / static_cast<double>(audio->sampleRate)) / tempo,
            k_Relaxed);
    }
    voice.peakLeft.store(std::max(voice.peakLeft.load(k_Relaxed), peakLeft), k_Relaxed);
    voice.peakRight.store(std::max(voice.peakRight.load(k_Relaxed), peakRight), k_Relaxed);

    if (ended) {
        voice.playing = false;
        voice.readPos = startPos;
        voice.positionFrames.store(startPos, k_Relaxed);
        voice.finished.store(true, std::memory_order_release);
        voice.gainsPrimed = false;
        if (fx) fx->stretcher().clear();
        voice.stActive = false;
        if (voice.rampRunning) {
            voice.rampRunning = false;
            voice.volume = voice.volumeTarget = voice.rampTo;
            voice.currentVolume.store(voice.volume, k_Relaxed);
            voice.rampActive.store(false, k_Relaxed);
            voice.rampFinished.store(true, std::memory_order_release);
        }
    }
}

// --- Publicación al hilo de UI ---

void PortAudioBackend::onVuTimerTick()
{
    struct Report
    {
        int id;
        float left;
        float right;
        float position;
        bool finished;
        bool reportVolume;
        float volume;
        bool rampFinished;
        bool armedFired;
    };
    QVarLengthArray<Report, 64> reports;
    QList<int> orphanRampsDone;
    {
        QMutexLocker lock(&m_voiceMutex);
        for (const auto& voice : std::as_const(m_voices)) {
            const std::int64_t frames = voice->audio ? voice->audio->frameCount() : 0;
            const double posFrames = voice->positionFrames.load(k_Relaxed);
            const float position =
                frames > 0 ? static_cast<float>(
                                 std::clamp(posFrames / static_cast<double>(frames), 0.0, 1.0))
                           : 0.0f;
            const bool rampDone = voice->rampFinished.exchange(false, std::memory_order_acquire);
            const bool dirty = voice->volumeDirty.exchange(false, k_Relaxed);
            const bool active = voice->rampActive.load(k_Relaxed);
            reports.append({ voice->id, voice->peakLeft.exchange(0.0f, k_Relaxed),
                             voice->peakRight.exchange(0.0f, k_Relaxed), position,
                             voice->finished.exchange(false, k_Relaxed),
                             rampDone || dirty || active, voice->currentVolume.load(k_Relaxed),
                             rampDone,
                             voice->armedStartFired.exchange(false, std::memory_order_acquire) });
        }
    }
    for (const Report& r : reports) {
        if (m_orphanDeadlines.contains(r.id)) {
            if (r.rampFinished) orphanRampsDone.append(r.id);
            continue; // voz huérfana: ya no es de ningún canal
        }
        emit vuLevelReady(r.id, r.left, r.right);
        emit voicePositionReady(r.id, r.position);
        if (r.reportVolume) emit voiceVolumeReady(r.id, r.volume);
        if (r.armedFired) emit voiceArmedStartFired(r.id);
        if (r.rampFinished) emit voiceRampFinished(r.id);
        if (r.finished) emit voiceFinished(r.id);
    }
    emit channelBusVuReady(m_channelBusPeakLeft.exchange(0.0f, k_Relaxed),
                           m_channelBusPeakRight.exchange(0.0f, k_Relaxed));

    for (int b = 1; b < k_MaxBuses; ++b) {
        const float l = m_bus[b].peakLeft.exchange(0.0f, k_Relaxed);
        const float r = m_bus[b].peakRight.exchange(0.0f, k_Relaxed);
        if (liveBusRoute(b) >= 0 || m_busRoute[b].load(k_Relaxed) >= 0)
            emit outputBusVuReady(b, l, r);
    }
    emit outputBusVuReady(0, m_bus[0].peakLeft.exchange(0.0f, k_Relaxed),
                          m_bus[0].peakRight.exchange(0.0f, k_Relaxed));

    const float lufs = m_bus[0].shortTermLufs.load(k_Relaxed);
    if (std::fabs(lufs - m_lastReportedLufs) > 0.05f) {
        m_lastReportedLufs = lufs;
        emit masterLoudnessReady(lufs);
    }

    const float reduction = m_bus[0].reductionDb.load(k_Relaxed);
    if (std::fabs(reduction - m_lastReportedReduction) > 0.05f) {
        m_lastReportedReduction = reduction;
        emit limiterReductionReady(reduction);
    }

    if (++m_statsReportTicks >= k_StatsReportEveryTicks) {
        m_statsReportTicks = 0;
        const RenderStats stats = renderStats();
        if (stats.lateBlocks != m_reportedLateBlocks || stats.underflows != m_reportedUnderflows) {
            qCWarning(lcPortAudio).nospace()
                << "audio glitches: +" << (stats.lateBlocks - m_reportedLateBlocks)
                << " late blocks, +" << (stats.underflows - m_reportedUnderflows)
                << " underflows (total " << stats.lateBlocks << " / " << stats.underflows << " of "
                << stats.blocks << " blocks; worst " << stats.maxBlockMs << " ms, budget "
                << stats.budgetMs << " ms)";
            m_reportedLateBlocks = stats.lateBlocks;
            m_reportedUnderflows = stats.underflows;
        }
    }

    releaseExpiredOrphans(orphanRampsDone);
    checkStreamHealth();
    reclaim();
}

void PortAudioBackend::checkStreamHealth()
{
    PaStream* streams[2] = { m_streamMain, m_streamAux };
    const PaDeviceIndex devices[2] = { m_mainDeviceIndex, m_auxDeviceIndex };
    for (int r = 0; r < 2; ++r) {
        if (!streams[r]) {
            m_healthStalledTicks[r] = 0;
            m_healthReported[r] = false;
            continue;
        }
        const std::uint64_t epoch = m_routeSync[r].epoch.load(k_Relaxed);
        if (epoch != m_healthEpoch[r]) {
            m_healthEpoch[r] = epoch;
            m_healthStalledTicks[r] = 0;
            if (m_healthReported[r]) {
                m_healthReported[r] = false;
                qCInfo(lcPortAudio) << (r ? "AUX" : "main") << "audio output recovered";
            }
            continue;
        }
        if (++m_healthStalledTicks[r] < k_StallTicks || m_healthReported[r]) continue;
        m_healthReported[r] = true;
        const PaDeviceInfo* di = devices[r] != paNoDevice ? Pa_GetDeviceInfo(devices[r]) : nullptr;
        const QString name = di ? QString::fromUtf8(di->name) : tr("unknown device");
        qCWarning(lcPortAudio) << (r ? "AUX" : "main")
                               << "audio output stopped responding:" << name;
        emit errorOccurred(r ? tr("The AUX audio output stopped responding (%1). Check that the "
                                  "device is still connected.")
                                   .arg(name)
                             : tr("The audio output stopped responding (%1). Check that the "
                                  "device is still connected.")
                                   .arg(name));
    }
}
