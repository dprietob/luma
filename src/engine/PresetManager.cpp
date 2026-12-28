// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "PresetManager.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "MasterBus.h"
#include "TrackLibrary.h"
#include "TrackTimeline.h"

#include <QColor>
#include <QFileInfo>
#include <QHash>
#include <QScopedValueRollback>
#include <QVariantMap>
#include <QJsonArray>
#include <QLoggingCategory>

#include <algorithm>

Q_LOGGING_CATEGORY(lcPreset, "luma.preset")

namespace {
constexpr float k_DefaultChannelMasterVolume = 0.85f;
constexpr float k_DefaultChannelVolume = 0.8f;
constexpr int k_DefaultFadeSeconds = 2;
const QColor k_DefaultChannelColor = AudioChannel::defaultColor();

QHash<int, QJsonObject> indexById(const QJsonArray& array)
{
    QHash<int, QJsonObject> byId;
    for (const QJsonValue& v : array) {
        const QJsonObject o = v.toObject();
        byId.insert(o.value(QStringLiteral("id")).toInt(-1), o);
    }
    return byId;
}
}

PresetManager::PresetManager(AudioEngine* engine, MasterBus* masterBus, QObject* parent)
    : QObject(parent)
    , m_engine(engine)
    , m_masterBus(masterBus)
    , m_scenes(k_PresetCount)
    , m_meta(k_PresetCount)
{
    Q_ASSERT_X(m_engine && m_masterBus, "PresetManager", "all dependencies must be injected");
    for (int i = 0; i < k_PresetCount; ++i) m_meta[i].name = defaultPresetName(i);
    connect(m_masterBus, &MasterBus::channelMasterVolumeChanged, this,
            &PresetManager::markActiveDirty);

    wireChannelBindings();
    connect(m_engine, &AudioEngine::channelCountChanged, this,
            &PresetManager::onChannelCountChanged);
}

void PresetManager::wireChannelBindings()
{
    for (int i = 0; i < m_engine->channelCount(); ++i) {
        if (const AudioChannel* ch = m_engine->channelAt(i)) {
            connect(ch, &AudioChannel::filePathChanged, this, &PresetManager::bumpBindings,
                    Qt::UniqueConnection);
            connect(ch, &AudioChannel::loadStateChanged, this, &PresetManager::updateLoadTracking,
                    Qt::UniqueConnection);
            // Cualquier cambio de configuración marca el preset activo.
            for (const auto sig : { &AudioChannel::filePathChanged, &AudioChannel::volumeChanged,
                                    &AudioChannel::panChanged, &AudioChannel::nameChanged,
                                    &AudioChannel::colorChanged, &AudioChannel::loopChanged,
                                    &AudioChannel::auxChanged, &AudioChannel::mutedChanged,
                                    &AudioChannel::soloChanged, &AudioChannel::fadeSecondsChanged,
                                    &AudioChannel::fadeModeChanged, &AudioChannel::fadeMaxChanged,
                                    &AudioChannel::fadeMinChanged })
                connect(ch, sig, this, &PresetManager::markActiveDirty, Qt::UniqueConnection);
            const ChannelEffects* fx = ch->effects();
            for (const auto sig : { &ChannelEffects::reverbChanged, &ChannelEffects::pitchChanged,
                                    &ChannelEffects::speedChanged, &ChannelEffects::eqChanged,
                                    &ChannelEffects::chainOrderChanged })
                connect(fx, sig, this, &PresetManager::markActiveDirty, Qt::UniqueConnection);
            connect(ch->timeline(), &TrackTimeline::regionEdited, this,
                    &PresetManager::markActiveDirty, Qt::UniqueConnection);
        }
    }
}

// --- Nombre, color y cambios pendientes ---

QString PresetManager::defaultPresetName(int index) { return tr("Preset %1").arg(index + 1); }

QVariantList PresetManager::presets() const
{
    QVariantList out;
    for (const PresetMeta& m : m_meta)
        out.append(QVariantMap { { QStringLiteral("name"), m.name },
                                 { QStringLiteral("color"), m.color },
                                 { QStringLiteral("dirty"), m.dirty } });
    return out;
}

QString PresetManager::presetName(int index) const
{
    return index >= 0 && index < k_PresetCount ? m_meta.at(index).name : QString();
}

QVariantMap PresetManager::channelInfo(int preset, int channel) const
{
    if (preset < 0 || preset >= m_scenes.size()) return {};
    const QJsonObject scene = preset == m_activeIndex ? captureScene() : m_scenes.at(preset);
    for (const QJsonValue& v : scene.value(QStringLiteral("channels")).toArray()) {
        const QJsonObject ch = v.toObject();
        if (ch.value(QStringLiteral("id")).toInt(-1) != channel) continue;
        const QString path = ch.value(QStringLiteral("filePath")).toString();
        const QJsonObject region = ch.value(QStringLiteral("region")).toObject();
        const bool hasRegion = region.value(QStringLiteral("enabled")).toBool(true) &&
                               (region.value(QStringLiteral("hasStart")).toBool(false) ||
                                region.value(QStringLiteral("hasEnd")).toBool(false));
        const TrackLibrary* library = m_engine->trackLibrary();
        return { { QStringLiteral("filePath"), path },
                 { QStringLiteral("durationSeconds"),
                   library && !path.isEmpty() ? library->durationOf(path) / 1000.0 : 0.0 },
                 { QStringLiteral("hasRegion"), hasRegion },
                 { QStringLiteral("region"), region.toVariantMap() } };
    }
    return {};
}

double PresetManager::storedVolume(int preset, int channel) const
{
    if (preset < 0 || preset >= m_scenes.size()) return -1.0;
    for (const QJsonValue& v : m_scenes.at(preset).value(QStringLiteral("channels")).toArray()) {
        const QJsonObject ch = v.toObject();
        if (ch.value(QStringLiteral("id")).toInt(-1) == channel)
            return ch.value(QStringLiteral("volume")).toDouble(k_DefaultChannelVolume);
    }
    return -1.0;
}

QColor PresetManager::presetColor(int index) const
{
    return index >= 0 && index < k_PresetCount ? m_meta.at(index).color : QColor();
}

bool PresetManager::presetDirty(int index) const
{
    return index >= 0 && index < k_PresetCount && m_meta.at(index).dirty;
}

void PresetManager::setPresetName(int index, const QString& name)
{
    if (index < 0 || index >= k_PresetCount) return;
    const QString trimmed = name.trimmed().isEmpty() ? defaultPresetName(index) : name.trimmed();
    if (m_meta[index].name == trimmed) return;
    m_meta[index].name = trimmed;
    m_meta[index].dirty = true;
    emit presetsChanged();
}

void PresetManager::setPresetColor(int index, const QColor& color)
{
    if (index < 0 || index >= k_PresetCount || m_meta[index].color == color) return;
    m_meta[index].color = color;
    m_meta[index].dirty = true;
    emit presetsChanged();
}

void PresetManager::markActiveDirty()
{
    if (m_applying || m_meta[m_activeIndex].dirty) return;
    m_meta[m_activeIndex].dirty = true;
    emit presetsChanged();
}

void PresetManager::markAllClean()
{
    bool changed = false;
    for (PresetMeta& m : m_meta) {
        changed = changed || m.dirty;
        m.dirty = false;
    }
    if (changed) emit presetsChanged();
}

double PresetManager::crossfadeSeconds() const { return m_crossfadeSeconds; }

void PresetManager::setCrossfadeSeconds(double seconds)
{
    const double clamped = std::clamp(seconds, 0.0, k_MaxCrossfadeSeconds);
    if (qFuzzyCompare(1.0 + m_crossfadeSeconds, 1.0 + clamped)) return;
    m_crossfadeSeconds = clamped;
    emit crossfadeSecondsChanged();
}

void PresetManager::beginLoadTracking()
{
    m_loadTotal = 0;
    for (int i = 0; i < m_engine->channelCount(); ++i)
        if (const AudioChannel* ch = m_engine->channelAt(i);
            ch && ch->loadState() == AudioChannel::LoadLoading)
            ++m_loadTotal;
    m_tracking = m_loadTotal > 0;
    setLoadProgress(m_tracking ? 0.0 : 1.0);
    setLoading(m_tracking);
}

void PresetManager::updateLoadTracking()
{
    if (!m_tracking) return;
    int remaining = 0;
    for (int i = 0; i < m_engine->channelCount(); ++i)
        if (const AudioChannel* ch = m_engine->channelAt(i);
            ch && ch->loadState() == AudioChannel::LoadLoading)
            ++remaining;
    m_loadTotal = std::max(m_loadTotal, remaining);
    setLoadProgress(m_loadTotal > 0 ? static_cast<qreal>(m_loadTotal - remaining) / m_loadTotal
                                    : 1.0);
    if (remaining == 0) {
        m_tracking = false;
        setLoading(false);
    }
}

void PresetManager::onChannelCountChanged()
{
    const int n = m_engine->channelCount();
    for (int p = 0; p < k_PresetCount; ++p) {
        QJsonObject scene = m_scenes.at(p);
        if (!scene.contains(QStringLiteral("channels"))) continue;
        const QJsonArray channels = scene.value(QStringLiteral("channels")).toArray();
        QJsonArray kept;
        for (const QJsonValue& v : channels)
            if (v.toObject().value(QStringLiteral("id")).toInt(-1) < n) kept.append(v);
        scene[QStringLiteral("channels")] = kept;
        m_scenes[p] = scene;
    }
    wireChannelBindings();
    bumpBindings();
}

int PresetManager::count() const { return k_PresetCount; }
int PresetManager::activePreset() const { return m_activeIndex; }
int PresetManager::bindingsRevision() const { return m_bindingsRevision; }
bool PresetManager::loading() const { return m_loading; }
qreal PresetManager::loadProgress() const { return m_loadProgress; }

void PresetManager::setLoadProgress(qreal progress)
{
    const qreal clamped = std::clamp(progress, 0.0, 1.0);
    if (qFuzzyCompare(m_loadProgress, clamped)) return;
    m_loadProgress = clamped;
    emit loadProgressChanged();
}

void PresetManager::setLoading(bool loading)
{
    if (m_loading == loading) return;
    m_loading = loading;
    emit loadingChanged();
}

void PresetManager::bumpBindings()
{
    ++m_bindingsRevision;
    emit bindingsChanged();
}

QString PresetManager::bindingsFor(const QString& filePath) const
{
    if (filePath.isEmpty()) return {};

    QStringList tokens;
    for (int p = 0; p < k_PresetCount; ++p) {
        if (p == m_activeIndex) {
            for (int c = 0; c < m_engine->channelCount(); ++c) {
                const AudioChannel* ch = m_engine->channelAt(c);
                if (ch && ch->filePath() == filePath)
                    tokens << QStringLiteral("P%1·C%2").arg(p + 1).arg(c + 1);
            }
        } else {
            const QJsonArray channels = m_scenes.at(p).value(QStringLiteral("channels")).toArray();
            for (const QJsonValue& v : channels) {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("filePath")).toString() == filePath)
                    tokens << QStringLiteral("P%1·C%2").arg(p + 1).arg(
                        o.value(QStringLiteral("id")).toInt() + 1);
            }
        }
    }
    return tokens.join(QStringLiteral(", "));
}

void PresetManager::unbindTrackEverywhere(const QString& filePath)
{
    if (filePath.isEmpty()) return;

    bool changed = false;

    for (int c = 0; c < m_engine->channelCount(); ++c) {
        AudioChannel* ch = m_engine->channelAt(c);
        if (ch && ch->filePath() == filePath) {
            ch->unbindTrack();
            changed = true;
        }
    }

    for (int p = 0; p < k_PresetCount; ++p) {
        if (p == m_activeIndex) continue;

        QJsonObject scene = m_scenes.at(p);
        const QJsonArray channels = scene.value(QStringLiteral("channels")).toArray();
        QJsonArray updated;
        bool sceneChanged = false;
        for (const QJsonValue& v : channels) {
            QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("filePath")).toString() == filePath) {
                o.remove(QStringLiteral("filePath"));
                sceneChanged = true;
            }
            updated.append(o);
        }
        if (sceneChanged) {
            scene[QStringLiteral("channels")] = updated;
            m_scenes[p] = scene;
            changed = true;
        }
    }

    if (changed) bumpBindings();
}

void PresetManager::selectPreset(int index)
{
    // Se puede cambiar de preset aunque el anterior siga cargando: las cargas
    // de los canales que vuelven a cambiar se descartan.
    if (index < 0 || index >= k_PresetCount || index == m_activeIndex) return;

    m_scenes[m_activeIndex] = captureScene();
    m_activeIndex = index;
    applyScene(m_scenes.at(index));
    beginLoadTracking();

    qCInfo(lcPreset) << "active preset:" << m_activeIndex;
    emit activePresetChanged();
    emit presetsChanged();
    bumpBindings();
}

QStringList PresetManager::allTrackPaths() const
{
    QStringList paths;
    for (int p = 0; p < k_PresetCount; ++p) {
        if (p == m_activeIndex) {
            for (int c = 0; c < m_engine->channelCount(); ++c)
                if (const AudioChannel* ch = m_engine->channelAt(c);
                    ch && !ch->filePath().isEmpty())
                    paths << ch->filePath();
            continue;
        }
        const QJsonArray channels = m_scenes.at(p).value(QStringLiteral("channels")).toArray();
        for (const QJsonValue& v : channels) {
            const QString path = v.toObject().value(QStringLiteral("filePath")).toString();
            if (!path.isEmpty()) paths << path;
        }
    }
    paths.removeDuplicates();
    return paths;
}

void PresetManager::replaceTrackPath(const QString& oldPath, const QString& newPath)
{
    if (oldPath.isEmpty() || newPath.isEmpty()) return;
    // oldPath == newPath es normal: la pista reubicada se copia de nuevo a
    // tracklist/ con el mismo nombre. Las escenas no cambian, pero los canales
    // que quedaron en error deben recargarla.
    for (int p = 0; p < k_PresetCount && oldPath != newPath; ++p) {
        if (p == m_activeIndex) continue;
        QJsonObject scene = m_scenes.at(p);
        QJsonArray channels = scene.value(QStringLiteral("channels")).toArray();
        bool changed = false;
        for (qsizetype i = 0; i < channels.size(); ++i) {
            QJsonObject o = channels.at(i).toObject();
            if (o.value(QStringLiteral("filePath")).toString() != oldPath) continue;
            o[QStringLiteral("filePath")] = newPath;
            channels[i] = o;
            changed = true;
        }
        if (changed) {
            scene[QStringLiteral("channels")] = channels;
            m_scenes[p] = scene;
        }
    }
    bool rebound = false;
    for (int c = 0; c < m_engine->channelCount(); ++c) {
        AudioChannel* ch = m_engine->channelAt(c);
        if (!ch || ch->filePath() != oldPath) continue;
        // Conserva la configuración del canal: solo cambia la pista.
        const QJsonObject region = ch->timeline()->toJson();
        if (m_engine->bindTrack(c, newPath)) ch->timeline()->applyJson(region);
        rebound = true;
    }
    if (rebound) beginLoadTracking();
    bumpBindings();
}

// --- Captura / aplicación de escenas ---

QJsonObject PresetManager::captureScene() const
{
    QJsonObject scene;
    scene[QStringLiteral("channelMasterVolume")] = m_masterBus->channelMasterVolume();

    QJsonArray channels;
    for (int i = 0; i < m_engine->channelCount(); ++i) {
        const AudioChannel* ch = m_engine->channelAt(i);
        if (!ch) continue;
        QJsonObject o;
        o[QStringLiteral("id")] = ch->id();
        o[QStringLiteral("name")] = ch->name();
        if (!ch->filePath().isEmpty()) o[QStringLiteral("filePath")] = ch->filePath();
        o[QStringLiteral("volume")] = ch->volume();
        o[QStringLiteral("pan")] = ch->pan();
        o[QStringLiteral("color")] = ch->color().name(QColor::HexRgb);
        o[QStringLiteral("fadeSeconds")] = ch->fadeSeconds();
        o[QStringLiteral("fadeMode")] = ch->fadeMode();
        o[QStringLiteral("fadeMax")] = ch->fadeMax();
        o[QStringLiteral("fadeMin")] = ch->fadeMin();
        o[QStringLiteral("loop")] = ch->loop();
        o[QStringLiteral("aux")] = ch->aux(); // versiones anteriores
        o[QStringLiteral("output")] = ch->output();
        o[QStringLiteral("muted")] = ch->muted();
        o[QStringLiteral("solo")] = ch->solo();
        o[QStringLiteral("effects")] = ch->effects()->toJson();
        o[QStringLiteral("region")] = ch->timeline()->toJson();
        channels.append(o);
    }
    scene[QStringLiteral("channels")] = channels;

    return scene;
}

void PresetManager::applyScene(const QJsonObject& scene)
{
    const QScopedValueRollback<bool> applying(m_applying, true);
    // Sin processEvents ni esperas: las pistas nuevas se cargan en segundo
    // plano (AudioChannel::bindTrack) y la configuración se aplica ya; las
    // órdenes se acumulan en la voz hasta que su audio está listo.
    m_masterBus->setChannelMasterVolume(static_cast<float>(
        scene.value(QStringLiteral("channelMasterVolume")).toDouble(k_DefaultChannelMasterVolume)));

    const QHash<int, QJsonObject> channels =
        indexById(scene.value(QStringLiteral("channels")).toArray());
    const int total = m_engine->channelCount();
    const double fade = std::max(m_crossfadeSeconds, k_MinReleaseFadeSeconds);
    bool anyContinues = false;

    for (int id = 0; id < total; ++id) {
        AudioChannel* ch = m_engine->channelAt(id);
        if (!ch) continue;

        const auto it = channels.constFind(id);
        const QJsonObject o = it == channels.constEnd() ? QJsonObject() : it.value();
        const QString path = o.value(QStringLiteral("filePath")).toString();
        const bool sameTrack =
            !path.isEmpty() && ch->filePath() == path && ch->loadState() != AudioChannel::LoadError;
        const float volume =
            static_cast<float>(o.value(QStringLiteral("volume")).toDouble(k_DefaultChannelVolume));

        if (sameTrack) {
            // Misma pista: sigue sonando sin cortes; solo cambia su configuración.
            const bool sounding = ch->isPlaying();
            anyContinues = anyContinues || sounding;
            ch->setPan(static_cast<float>(o.value(QStringLiteral("pan")).toDouble(0.0)));
            ch->setLoop(o.value(QStringLiteral("loop")).toBool(false));
            ch->setOutput(AudioChannel::outputFromJson(o));
            ch->setMuted(o.value(QStringLiteral("muted")).toBool(false));
            ch->setSolo(o.value(QStringLiteral("solo")).toBool(false));
            ch->effects()->applyJson(o.value(QStringLiteral("effects")).toObject());
            ch->timeline()->applyJson(o.value(QStringLiteral("region")).toObject());
            if (sounding && m_crossfadeSeconds > 0.0)
                ch->fadeTo(volume, m_crossfadeSeconds, 0, false);
            else
                ch->setVolume(volume);
        } else {
            // Pista distinta (o ninguna): la que suena se funde y se suelta.
            if (ch->isPlaying() || ch->isPaused())
                ch->detachVoice(fade);
            else
                ch->releaseAudio();
            ch->updateVuLevel(0.0f, 0.0f);
            ch->reset();
            if (!path.isEmpty() && !m_engine->bindTrack(id, path))
                qCWarning(lcPreset) << "channel" << id << "could not load" << path;
            ch->setVolume(volume);
            ch->setPan(static_cast<float>(o.value(QStringLiteral("pan")).toDouble(0.0)));
            ch->setLoop(o.value(QStringLiteral("loop")).toBool(false));
            ch->setOutput(AudioChannel::outputFromJson(o));
            ch->setMuted(o.value(QStringLiteral("muted")).toBool(false));
            ch->setSolo(o.value(QStringLiteral("solo")).toBool(false));
            ch->effects()->applyJson(o.value(QStringLiteral("effects")).toObject());
            ch->timeline()->applyJson(o.value(QStringLiteral("region")).toObject());
        }

        if (it == channels.constEnd()) {
            ch->setName(AudioChannel::defaultName(id));
            ch->setColor(k_DefaultChannelColor);
            continue;
        }

        const QString savedName = o.value(QStringLiteral("name")).toString();
        ch->setName(savedName.isEmpty() ? AudioChannel::defaultName(id) : savedName);
        ch->setColor(
            QColor(o.value(QStringLiteral("color")).toString(k_DefaultChannelColor.name())));
        ch->setFadeSeconds(o.value(QStringLiteral("fadeSeconds")).toInt(k_DefaultFadeSeconds));
        ch->setFadeMode(o.value(QStringLiteral("fadeMode")).toInt(0));
        ch->setFadeMax(static_cast<float>(o.value(QStringLiteral("fadeMax")).toDouble(1.0)));
        ch->setFadeMin(static_cast<float>(o.value(QStringLiteral("fadeMin")).toDouble(0.0)));
    }

    // Si nada sigue sonando, el VU master no debe quedarse congelado en el
    // último valor hasta el siguiente tick del backend.
    if (!anyContinues) m_masterBus->updateMasterVu(0.0f, 0.0f);
}

// --- Persistencia ---

QJsonObject PresetManager::toJson() const
{
    QJsonArray presets;
    for (int i = 0; i < k_PresetCount; ++i) {
        presets.append(i == m_activeIndex ? captureScene() : m_scenes.at(i));
    }
    QJsonObject root;
    root[QStringLiteral("activePreset")] = m_activeIndex;
    root[QStringLiteral("channelCount")] = m_engine->channelCount();
    root[QStringLiteral("presets")] = presets;

    QJsonArray channelOrder;
    for (const QVariant& v : m_engine->channelOrder()) channelOrder.append(v.toInt());
    root[QStringLiteral("channelOrder")] = channelOrder;

    root[QStringLiteral("gridMode")] = m_engine->gridMode();
    root[QStringLiteral("presetCrossfadeSeconds")] = m_crossfadeSeconds;

    QJsonArray meta;
    for (int i = 0; i < k_PresetCount; ++i) {
        QJsonObject m;
        if (m_meta.at(i).name != defaultPresetName(i))
            m[QStringLiteral("name")] = m_meta.at(i).name;
        if (m_meta.at(i).color.isValid())
            m[QStringLiteral("color")] = m_meta.at(i).color.name(QColor::HexRgb);
        meta.append(m);
    }
    root[QStringLiteral("presetMeta")] = meta;

    return root;
}

void PresetManager::applyJson(const QJsonObject& root)
{
    const QScopedValueRollback<bool> applying(m_applying, true);
    const QJsonArray meta = root.value(QStringLiteral("presetMeta")).toArray();
    for (int i = 0; i < k_PresetCount; ++i) {
        const QJsonObject m = i < meta.size() ? meta.at(i).toObject() : QJsonObject();
        const QString name = m.value(QStringLiteral("name")).toString();
        m_meta[i].name = name.isEmpty() ? defaultPresetName(i) : name;
        m_meta[i].color = m.contains(QStringLiteral("color"))
                              ? QColor(m.value(QStringLiteral("color")).toString())
                              : QColor();
        m_meta[i].dirty = false;
    }

    m_engine->setChannelCount(
        root.value(QStringLiteral("channelCount")).toInt(AudioEngine::k_DefaultChannelCount));

    const QJsonArray presets = root.value(QStringLiteral("presets")).toArray();
    for (int i = 0; i < k_PresetCount; ++i)
        m_scenes[i] = i < presets.size() ? presets.at(i).toObject() : QJsonObject();

    setCrossfadeSeconds(root.value(QStringLiteral("presetCrossfadeSeconds")).toDouble(0.0));
    m_activeIndex =
        qBound(0, root.value(QStringLiteral("activePreset")).toInt(0), k_PresetCount - 1);
    applyScene(m_scenes.at(m_activeIndex));
    beginLoadTracking();

    if (root.contains(QStringLiteral("channelOrder"))) {
        QVariantList order;
        for (const QJsonValue& v : root.value(QStringLiteral("channelOrder")).toArray())
            order.append(v.toInt());
        m_engine->setChannelOrder(order);
    }

    m_engine->setGridMode(root.value(QStringLiteral("gridMode")).toBool(false));

    emit activePresetChanged();
    emit presetsChanged();
    bumpBindings();
}
