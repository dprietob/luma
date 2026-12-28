// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "control/ControlCommands.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "TrackTimeline.h"
#include "UndoManager.h"
#include "cues/CueList.h"
#include "dsp/Decibels.h"
#include "flows/FlowManager.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMetaMethod>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(lcCommands, "luma.commands")

ControlCommands::ControlCommands(AudioEngine* engine, PresetManager* presets, CueList* cues,
                                 FlowManager* flows, UndoManager* undo, QObject* parent)
    : QObject(parent)
    , m_engine(engine)
    , m_master(engine ? engine->masterBus() : nullptr)
    , m_library(engine ? engine->trackLibrary() : nullptr)
    , m_presets(presets)
    , m_cues(cues)
    , m_flows(flows)
    , m_undo(undo)
{
    Q_ASSERT_X(m_engine && m_master && m_library && m_presets && m_undo, "ControlCommands",
               "engine, presets and undo must be injected");
}

int ControlCommands::selectedChannel() const { return m_selected; }
UndoManager* ControlCommands::undoManager() const { return m_undo; }

AudioChannel* ControlCommands::channel(int id) const
{
    return id >= 0 && id < m_engine->channelCount() ? m_engine->channelAt(id) : nullptr;
}

bool ControlCommands::locked(const char* name)
{
    if (!m_showMode) return false;
    qCDebug(lcCommands) << name << "rejected: show mode";
    emit rejectedInShowMode(QString::fromLatin1(name));
    return true;
}

bool ControlCommands::showMode() const { return m_showMode; }

void ControlCommands::setShowMode(bool on)
{
    if (on == m_showMode) return;
    m_showMode = on;
    qCDebug(lcCommands) << (on ? "show mode on" : "show mode off");
    emit showModeChanged();
}

int ControlCommands::goGuardMs() const { return m_goGuardMs; }

void ControlCommands::setGoGuardMs(int ms)
{
    ms = std::clamp(ms, 0, 5000);
    if (ms == m_goGuardMs) return;
    m_goGuardMs = ms;
    emit goGuardMsChanged();
}

bool ControlCommands::done(const char* name)
{
    qCDebug(lcCommands) << name;
    emit commandExecuted(QString::fromLatin1(name));
    return true;
}

// --- Transporte ---

bool ControlCommands::play(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack()) return false;
    ch->play();
    return done("play");
}

bool ControlCommands::pause(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->pause();
    return done("pause");
}

bool ControlCommands::stop(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->stop();
    return done("stop");
}

bool ControlCommands::togglePlay(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack()) return false;
    if (ch->isPlaying())
        ch->pause();
    else
        ch->play();
    return done("togglePlay");
}

bool ControlCommands::fadeIn(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack()) return false;
    ch->fadeIn();
    return done("fadeIn");
}

bool ControlCommands::fadeOut(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack()) return false;
    ch->fadeOut();
    return done("fadeOut");
}

bool ControlCommands::cancelFade(int id)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->cancelFade();
    return done("cancelFade");
}

bool ControlCommands::fade(int id, double targetDb, double seconds, int curve)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack() || seconds < 0.0) return false;
    const float target = dsp::dbToGain(static_cast<float>(targetDb));
    ch->fadeTo(target, seconds, curve, target <= 0.0f);
    return done("fade");
}

bool ControlCommands::setPlayhead(int id, double seconds)
{
    AudioChannel* ch = channel(id);
    if (!ch || !ch->hasTrack() || seconds < 0.0) return false;
    ch->setPlayhead(seconds);
    return done("setPlayhead");
}

bool ControlCommands::stopAll()
{
    m_engine->stopAll();
    return done("stopAll");
}

bool ControlCommands::panic()
{
    m_engine->panic();
    return done("panic");
}

// --- Niveles ---

bool ControlCommands::setVolume(int id, double gain)
{
    AudioChannel* ch = channel(id);
    if (!ch || gain < 0.0) return false;
    ch->setVolume(static_cast<float>(gain));
    return done("setVolume");
}

bool ControlCommands::setVolumeDb(int id, double db)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->setVolumeDb(static_cast<float>(db));
    return done("setVolumeDb");
}

bool ControlCommands::nudgeVolumeDb(int id, double deltaDb)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    // Desde silencio, el primer paso hacia arriba arranca en −60 dB.
    const float base = ch->volume() > 0.0f ? ch->volumeDb() : -60.0f;
    ch->setVolumeDb(
        std::clamp(base + static_cast<float>(deltaDb), dsp::k_SilenceDb, dsp::k_MaxFaderDb));
    return done("nudgeVolumeDb");
}

bool ControlCommands::setPan(int id, double pan)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->setPan(static_cast<float>(std::clamp(pan, -1.0, 1.0)));
    return done("setPan");
}

bool ControlCommands::setMasterVolume(double gain)
{
    if (gain < 0.0) return false;
    m_master->setChannelMasterVolume(static_cast<float>(gain));
    return done("setMasterVolume");
}

bool ControlCommands::setMasterVolumeDb(double db)
{
    m_master->setChannelMasterVolumeDb(static_cast<float>(db));
    return done("setMasterVolumeDb");
}

// --- Mute, solo, PFL ---

bool ControlCommands::mute(int id, bool on)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->setMuted(on);
    return done("mute");
}

bool ControlCommands::toggleMute(int id)
{
    AudioChannel* ch = channel(id);
    return ch && mute(id, !ch->muted());
}

bool ControlCommands::solo(int id, bool on)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->setSolo(on);
    return done("solo");
}

bool ControlCommands::toggleSolo(int id)
{
    AudioChannel* ch = channel(id);
    return ch && solo(id, !ch->solo());
}

bool ControlCommands::clearSolo()
{
    for (int i = 0; i < m_engine->channelCount(); ++i)
        if (AudioChannel* ch = m_engine->channelAt(i)) ch->setSolo(false);
    return done("clearSolo");
}

bool ControlCommands::pfl(int id, bool on)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->setPfl(on);
    return done("pfl");
}

bool ControlCommands::togglePfl(int id)
{
    AudioChannel* ch = channel(id);
    return ch && pfl(id, !ch->pfl());
}

bool ControlCommands::resetClip(int id)
{
    if (id == -1) {
        m_master->resetClip();
        return done("resetClip");
    }
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    ch->resetClip();
    return done("resetClip");
}

bool ControlCommands::selectChannel(int id)
{
    if (id != -1 && !channel(id)) return false;
    if (id != m_selected) {
        m_selected = id;
        emit selectedChannelChanged();
    }
    return done("selectChannel");
}

bool ControlCommands::selectNextChannel()
{
    const QList<int> order = m_engine->visibleOrder();
    if (order.isEmpty()) return false;
    const int at = static_cast<int>(order.indexOf(m_selected));
    return selectChannel(order.at(at < 0 ? 0 : std::min(at + 1, int(order.size()) - 1)));
}

bool ControlCommands::selectPreviousChannel()
{
    const QList<int> order = m_engine->visibleOrder();
    if (order.isEmpty()) return false;
    const int at = static_cast<int>(order.indexOf(m_selected));
    return selectChannel(order.at(at < 0 ? 0 : std::max(at - 1, 0)));
}

// --- Presets ---

bool ControlCommands::selectPreset(int index)
{
    if (index < 0 || index >= PresetManager::k_PresetCount) return false;
    m_presets->selectPreset(index);
    return done("selectPreset");
}

bool ControlCommands::renamePreset(int index, const QString& name)
{
    if (locked("renamePreset")) return false;
    if (index < 0 || index >= PresetManager::k_PresetCount) return false;
    const QString before = m_presets->presetName(index);
    m_undo->apply(
        tr("Rename preset"), [this, index, before]() { m_presets->setPresetName(index, before); },
        [this, index, name]() { m_presets->setPresetName(index, name); });
    return done("renamePreset");
}

bool ControlCommands::resetPresetColor(int index)
{
    if (locked("resetPresetColor")) return false;
    if (index < 0 || index >= PresetManager::k_PresetCount) return false;
    const QColor before = m_presets->presetColor(index);
    m_undo->apply(
        tr("Preset color"), [this, index, before]() { m_presets->setPresetColor(index, before); },
        [this, index]() { m_presets->setPresetColor(index, QColor()); });
    return done("resetPresetColor");
}

bool ControlCommands::setPresetColor(int index, const QColor& color)
{
    if (locked("setPresetColor")) return false;
    if (index < 0 || index >= PresetManager::k_PresetCount || !color.isValid()) return false;
    const QColor before = m_presets->presetColor(index);
    m_undo->apply(
        tr("Preset color"), [this, index, before]() { m_presets->setPresetColor(index, before); },
        [this, index, color]() { m_presets->setPresetColor(index, color); });
    return done("setPresetColor");
}

bool ControlCommands::setPresetCrossfade(double seconds)
{
    if (locked("setPresetCrossfade")) return false;
    if (seconds < 0.0) return false;
    m_presets->setCrossfadeSeconds(seconds);
    return done("setPresetCrossfade");
}

bool ControlCommands::setPanLaw(int law)
{
    if (locked("setPanLaw")) return false;
    if (law != 0 && law != 1) return false;
    m_engine->setPanLaw(law);
    return done("setPanLaw");
}

// --- Cues ---

bool ControlCommands::go()
{
    // Protección del GO: un segundo GO demasiado pronto (doble pulsación, un
    // pedal que rebota, la mesa y el teclado a la vez) se ignora.
    if (m_goGuardMs > 0 && m_lastGo.isValid() && m_lastGo.elapsed() < m_goGuardMs) {
        qCDebug(lcCommands) << "go ignored: too soon";
        emit goIgnored();
        return false;
    }
    if (!m_cues || !m_cues->go()) return false;
    m_lastGo.start();
    return done("go");
}

bool ControlCommands::back()
{
    if (!m_cues || !m_cues->back()) return false;
    return done("back");
}

bool ControlCommands::cancelCues()
{
    if (!m_cues) return false;
    m_cues->cancel();
    return done("cancelCues");
}

bool ControlCommands::rehearseFrom(int index)
{
    if (!m_cues || !m_cues->rehearseFrom(index)) return false;
    return done("rehearseFrom");
}

bool ControlCommands::setCueStandby(int index)
{
    if (!m_cues || index < 0 || index > m_cues->count()) return false;
    m_cues->setStandby(index);
    return done("setCueStandby");
}

bool ControlCommands::changeCues(const QString& text, const char* name,
                                 const std::function<bool()>& change)
{
    if (!m_cues) return false;
    const QJsonArray before = m_cues->toJson();
    const int standbyBefore = m_cues->standby();
    if (!change()) return false;
    const QJsonArray after = m_cues->toJson();
    const int standbyAfter = m_cues->standby();
    m_undo->push(
        text,
        [this, before, standbyBefore]() {
            m_cues->applyJson(before);
            m_cues->setStandby(standbyBefore);
        },
        [this, after, standbyAfter]() {
            m_cues->applyJson(after);
            m_cues->setStandby(standbyAfter);
        });
    return done(name);
}

QString ControlCommands::addCue(const QVariantMap& data, int index)
{
    if (locked("addCue")) return {};
    QString id;
    changeCues(tr("Add cue"), "addCue", [&]() {
        id = m_cues->addCue(data, index);
        return true;
    });
    return id;
}

bool ControlCommands::updateCue(const QString& id, const QVariantMap& data)
{
    if (locked("updateCue")) return false;
    return changeCues(tr("Edit cue"), "updateCue", [&]() { return m_cues->updateCue(id, data); });
}

bool ControlCommands::removeCue(const QString& id)
{
    if (locked("removeCue")) return false;
    return changeCues(tr("Remove cue"), "removeCue", [&]() { return m_cues->removeCue(id); });
}

bool ControlCommands::moveCue(int from, int to)
{
    if (locked("moveCue")) return false;
    return changeCues(tr("Move cue"), "moveCue", [&]() { return m_cues->moveCue(from, to); });
}

// --- Flows ---

bool ControlCommands::runFlow(const QString& id)
{
    if (!m_flows || id.isEmpty()) return false;
    m_flows->runFlow(id);
    return done("runFlow");
}

bool ControlCommands::stopFlow()
{
    if (!m_flows) return false;
    m_flows->stopFlow();
    return done("stopFlow");
}

bool ControlCommands::changeFlows(const QString& text, const char* name,
                                  const std::function<bool()>& change)
{
    if (!m_flows) return false;
    const QJsonArray before = m_flows->toJson();
    if (!change()) return false;
    const QJsonArray after = m_flows->toJson();
    if (before == after) return done(name);
    m_undo->push(
        text, [this, before]() { m_flows->applyJson(before); },
        [this, after]() { m_flows->applyJson(after); });
    return done(name);
}

QString ControlCommands::createFlow()
{
    if (locked("createFlow")) return {};
    QString id;
    changeFlows(tr("New flow"), "createFlow", [&]() {
        id = m_flows->createFlow();
        return !id.isEmpty();
    });
    return id;
}

bool ControlCommands::updateFlow(const QString& id, const QVariantMap& data)
{
    if (locked("updateFlow")) return false;
    return changeFlows(tr("Edit flow"), "updateFlow", [&]() {
        m_flows->updateFlow(id, data);
        return true;
    });
}

bool ControlCommands::renameFlow(const QString& id, const QString& name)
{
    if (locked("renameFlow")) return false;
    return changeFlows(tr("Rename flow"), "renameFlow", [&]() {
        m_flows->renameFlow(id, name);
        return true;
    });
}

bool ControlCommands::removeFlow(const QString& id)
{
    if (locked("removeFlow")) return false;
    return changeFlows(tr("Remove flow"), "removeFlow", [&]() {
        m_flows->removeFlow(id);
        return true;
    });
}

// --- Configuración del canal ---

bool ControlCommands::changeChannel(int id, const char* property, const QVariant& value,
                                    const QString& text, const char* name, bool merge)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    const QVariant before = ch->property(property);
    const QByteArray prop(property);
    m_undo->apply(
        text,
        [this, id, prop, before]() {
            if (AudioChannel* c = m_engine->channelAt(id)) c->setProperty(prop.constData(), before);
        },
        [this, id, prop, value]() {
            if (AudioChannel* c = m_engine->channelAt(id)) c->setProperty(prop.constData(), value);
        },
        merge ? QStringLiteral("ch%1:%2").arg(id).arg(QString::fromLatin1(prop)) : QString());
    return done(name);
}

bool ControlCommands::setChannelName(int id, const QString& name)
{
    if (locked("setChannelName")) return false;
    return changeChannel(id, "name", name, tr("Rename channel"), "setChannelName");
}

bool ControlCommands::setChannelColor(int id, const QColor& color)
{
    if (locked("setChannelColor")) return false;
    return color.isValid() &&
           changeChannel(id, "color", color, tr("Channel color"), "setChannelColor");
}

bool ControlCommands::resetChannelColor(int id)
{
    if (locked("resetChannelColor")) return false;
    return changeChannel(id, "color", AudioChannel::defaultColor(), tr("Channel color"),
                         "resetChannelColor");
}

bool ControlCommands::setLoop(int id, bool loop)
{
    return changeChannel(id, "loop", loop, tr("Loop"), "setLoop");
}

bool ControlCommands::setAux(int id, bool aux)
{
    if (locked("setAux")) return false;
    return changeChannel(id, "aux", aux, tr("AUX output"), "setAux");
}

bool ControlCommands::setOutput(int id, int output)
{
    if (locked("setOutput")) return false;
    return changeChannel(id, "output", std::clamp(output, 0, AudioChannel::k_MaxOutputs - 1),
                         tr("Channel output"), "setOutput");
}

bool ControlCommands::setFadeSeconds(int id, int seconds)
{
    if (locked("setFadeSeconds")) return false;
    return seconds >= 0 &&
           changeChannel(id, "fadeSeconds", seconds, tr("Fade time"), "setFadeSeconds", true);
}

bool ControlCommands::setFadeMode(int id, int mode)
{
    if (locked("setFadeMode")) return false;
    return changeChannel(id, "fadeMode", mode, tr("Fade curve"), "setFadeMode");
}

bool ControlCommands::setFadeMax(int id, double gain)
{
    if (locked("setFadeMax")) return false;
    return gain >= 0.0 && changeChannel(id, "fadeMax", static_cast<float>(gain),
                                        tr("Fade-in level"), "setFadeMax", true);
}

bool ControlCommands::setFadeMin(int id, double gain)
{
    if (locked("setFadeMin")) return false;
    return gain >= 0.0 && changeChannel(id, "fadeMin", static_cast<float>(gain),
                                        tr("Fade-out level"), "setFadeMin", true);
}

bool ControlCommands::changeEffects(int id, const QString& text, const QString& mergeKey,
                                    const char* name,
                                    const std::function<void(AudioChannel*)>& change)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    const QJsonObject before = ch->effects()->toJson();
    change(ch);
    const QJsonObject after = ch->effects()->toJson();
    if (before != after)
        m_undo->push(
            text,
            [this, id, before]() {
                if (AudioChannel* c = m_engine->channelAt(id)) c->effects()->applyJson(before);
            },
            [this, id, after]() {
                if (AudioChannel* c = m_engine->channelAt(id)) c->effects()->applyJson(after);
            },
            mergeKey);
    return done(name);
}

bool ControlCommands::setEffect(int id, const QString& property, const QVariant& value)
{
    if (locked("setEffect")) return false;
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    const QByteArray prop = property.toLatin1();
    const QMetaObject* mo = ch->effects()->metaObject();
    const int index = mo->indexOfProperty(prop.constData());
    if (index < 0 || !mo->property(index).isWritable()) return false;
    return changeEffects(
        id, tr("Effect"), QStringLiteral("fx%1:%2").arg(id).arg(property), "setEffect",
        [&](AudioChannel* c) { c->effects()->setProperty(prop.constData(), value); });
}

bool ControlCommands::setEqBand(int id, int band, double gainDb)
{
    if (locked("setEqBand")) return false;
    AudioChannel* ch = channel(id);
    if (!ch || band < 0 || band >= ch->effects()->eqBands().size()) return false;
    return changeEffects(
        id, tr("Equalizer"), QStringLiteral("eq%1:%2").arg(id).arg(band), "setEqBand",
        [&](AudioChannel* c) { c->effects()->setEqBandGain(band, static_cast<float>(gainDb)); });
}

bool ControlCommands::setChainOrder(int id, const QStringList& order)
{
    if (locked("setChainOrder")) return false;
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    QStringList sorted = order;
    sorted.sort();
    QStringList expected = ChannelEffects::defaultChainOrder();
    expected.sort();
    if (sorted != expected) return false;
    return changeEffects(id, tr("Effect order"), {}, "setChainOrder",
                         [&](AudioChannel* c) { c->effects()->setChainOrder(order); });
}

bool ControlCommands::resetEffect(int id, const QString& which)
{
    if (locked("resetEffect")) return false;
    static const std::array<std::pair<const char*, void (ChannelEffects::*)()>, 6> k_Resets { {
        { "reverb", &ChannelEffects::resetReverb },
        { "pitch", &ChannelEffects::resetPitch },
        { "speed", &ChannelEffects::resetSpeed },
        { "eq", &ChannelEffects::resetEq },
    } };
    for (const auto& [key, reset] : k_Resets) {
        if (which != QLatin1String(key)) continue;
        return changeEffects(id, tr("Reset effect"), {}, "resetEffect",
                             [reset = reset](AudioChannel* c) { (c->effects()->*reset)(); });
    }
    return false;
}

bool ControlCommands::changeRegion(int id, const QString& text, const char* name,
                                   const std::function<void(AudioChannel*)>& change)
{
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    const QJsonObject before = ch->timeline()->toJson();
    change(ch);
    const QJsonObject after = ch->timeline()->toJson();
    if (before != after)
        m_undo->push(
            text,
            [this, id, before]() {
                if (AudioChannel* c = m_engine->channelAt(id)) c->timeline()->applyJson(before);
            },
            [this, id, after]() {
                if (AudioChannel* c = m_engine->channelAt(id)) c->timeline()->applyJson(after);
            },
            QStringLiteral("region%1:%2").arg(id).arg(QString::fromLatin1(name)));
    return done(name);
}

bool ControlCommands::setRegionStart(int id, double fraction)
{
    if (locked("setRegionStart")) return false;
    return changeRegion(id, tr("Region start"), "setRegionStart", [&](AudioChannel* c) {
        c->timeline()->setStart(std::clamp(fraction, 0.0, 1.0));
    });
}

bool ControlCommands::setRegionEnd(int id, double fraction)
{
    if (locked("setRegionEnd")) return false;
    return changeRegion(id, tr("Region end"), "setRegionEnd", [&](AudioChannel* c) {
        c->timeline()->setEnd(std::clamp(fraction, 0.0, 1.0));
    });
}

bool ControlCommands::clearRegionStart(int id)
{
    if (locked("clearRegionStart")) return false;
    return changeRegion(id, tr("Region start"), "clearRegionStart",
                        [](AudioChannel* c) { c->timeline()->clearStart(); });
}

bool ControlCommands::clearRegionEnd(int id)
{
    if (locked("clearRegionEnd")) return false;
    return changeRegion(id, tr("Region end"), "clearRegionEnd",
                        [](AudioChannel* c) { c->timeline()->clearEnd(); });
}

bool ControlCommands::resetRegion(int id)
{
    if (locked("resetRegion")) return false;
    return changeRegion(id, tr("Reset region"), "resetRegion",
                        [](AudioChannel* c) { c->timeline()->reset(); });
}

bool ControlCommands::setRegionEnabled(int id, bool enabled)
{
    if (locked("setRegionEnabled")) return false;
    return changeRegion(id, tr("Region"), "setRegionEnabled",
                        [&](AudioChannel* c) { c->timeline()->setRegionEnabled(enabled); });
}

// --- Pistas ---

bool ControlCommands::bindTrack(int id, const QString& filePath)
{
    if (locked("bindTrack")) return false;
    AudioChannel* ch = channel(id);
    if (!ch || filePath.isEmpty()) return false;
    const QString before = ch->filePath();
    if (!m_engine->bindTrack(id, filePath)) return false;
    m_undo->push(
        tr("Assign track"),
        [this, id, before]() {
            if (before.isEmpty())
                m_engine->unbindChannel(id);
            else
                (void)m_engine->bindTrack(id, before);
        },
        [this, id, filePath]() { (void)m_engine->bindTrack(id, filePath); });
    return done("bindTrack");
}

bool ControlCommands::bindTrackUrl(int id, const QUrl& url)
{
    if (locked("bindTrackUrl")) return false;
    return url.isLocalFile() && bindTrack(id, url.toLocalFile());
}

bool ControlCommands::unbindChannel(int id)
{
    if (locked("unbindChannel")) return false;
    AudioChannel* ch = channel(id);
    if (!ch) return false;
    const QString before = ch->filePath();
    m_engine->unbindChannel(id);
    if (!before.isEmpty())
        m_undo->push(
            tr("Remove track from channel"),
            [this, id, before]() { (void)m_engine->bindTrack(id, before); },
            [this, id]() { m_engine->unbindChannel(id); });
    return done("unbindChannel");
}

bool ControlCommands::setNormalize(const QString& filePath, bool normalize)
{
    if (locked("setNormalize")) return false;
    if (filePath.isEmpty()) return false;
    const bool before = m_library->normalizeOf(filePath);
    m_undo->apply(
        tr("Normalize loudness"),
        [this, filePath, before]() { m_library->setNormalize(filePath, before); },
        [this, filePath, normalize]() { m_library->setNormalize(filePath, normalize); });
    return done("setNormalize");
}

bool ControlCommands::setTrackTags(const QString& filePath, const QStringList& tags)
{
    if (locked("setTrackTags")) return false;
    if (filePath.isEmpty()) return false;
    const QStringList before = m_library->tagsOf(filePath);
    m_undo->apply(
        tr("Track tags"), [this, filePath, before]() { m_library->setTags(filePath, before); },
        [this, filePath, tags]() { m_library->setTags(filePath, tags); });
    return done("setTrackTags");
}

bool ControlCommands::previewTrack(const QString& filePath)
{
    if (!m_engine->previewTrack(filePath)) return false;
    return done("previewTrack");
}

bool ControlCommands::stopPreview()
{
    m_engine->stopPreview();
    return done("stopPreview");
}

bool ControlCommands::unbindTrackEverywhere(const QString& filePath)
{
    if (locked("unbindTrackEverywhere")) return false;
    if (filePath.isEmpty()) return false;
    m_presets->unbindTrackEverywhere(filePath);
    m_undo->clear(); // las entradas que apuntaban a esa pista ya no son válidas
    return done("unbindTrackEverywhere");
}

bool ControlCommands::importTrackUrl(const QUrl& url)
{
    if (locked("importTrackUrl")) return false;
    if (!m_library->addFileFromUrl(url)) return false;
    return done("importTrackUrl");
}

bool ControlCommands::removeTrack(const QString& filePath)
{
    if (locked("removeTrack")) return false;
    if (!m_library->removeTrack(filePath)) return false;
    m_undo->clear();
    return done("removeTrack");
}

// --- Disposición ---

bool ControlCommands::setChannelOrder(const QVariantList& order)
{
    if (locked("setChannelOrder")) return false;
    const QVariantList before = m_engine->channelOrder();
    m_engine->setChannelOrder(order);
    const QVariantList after = m_engine->channelOrder();
    QVariantList wanted;
    for (const QVariant& v : order) wanted.append(v.toInt());
    if (after != wanted) return false; // no es una permutación válida de los canales
    if (before != after)
        m_undo->push(
            tr("Reorder channels"), [this, before]() { m_engine->setChannelOrder(before); },
            [this, after]() { m_engine->setChannelOrder(after); });
    return done("setChannelOrder");
}

bool ControlCommands::setChannelCount(int count)
{
    if (locked("setChannelCount")) return false;
    if (count < AudioEngine::k_MinChannelCount || count > AudioEngine::k_MaxChannelCount)
        return false;
    m_engine->setChannelCount(count);
    m_undo->clear(); // quitar canales borra su configuración: no se puede deshacer
    if (m_selected >= count) selectChannel(-1);
    return done("setChannelCount");
}

bool ControlCommands::setGridMode(bool grid)
{
    m_engine->setGridMode(grid);
    return done("setGridMode");
}

// --- Historial ---

bool ControlCommands::undo()
{
    if (locked("undo")) return false;
    if (!m_undo->canUndo()) return false;
    m_undo->undo();
    return done("undo");
}

bool ControlCommands::redo()
{
    if (locked("redo")) return false;
    if (!m_undo->canRedo()) return false;
    m_undo->redo();
    return done("redo");
}

// --- Por nombre ---

bool ControlCommands::execute(const QString& name, const QVariantList& args)
{
    const QByteArray wanted = name.toLatin1();
    if (wanted == "execute") return false;
    const QMetaObject* mo = metaObject();
    for (int i = mo->methodOffset(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() != QMetaMethod::Method || m.access() != QMetaMethod::Public ||
            m.name() != wanted || m.parameterCount() != args.size())
            continue;

        QVariantList converted;
        bool ok = true;
        for (int p = 0; p < m.parameterCount() && ok; ++p) {
            QVariant v = args.at(p);
            ok = v.convert(m.parameterMetaType(p));
            converted.append(v);
        }
        if (!ok) continue;

        // Llamada directa por el sistema de metaobjetos: argv[0] es el valor
        // de retorno y el resto, los argumentos ya convertidos a su tipo.
        std::array<void*, 11> argv {};
        bool boolResult = false;
        QString stringResult;
        const bool returnsBool = m.returnMetaType() == QMetaType::fromType<bool>();
        argv[0] = returnsBool ? static_cast<void*>(&boolResult) : static_cast<void*>(&stringResult);
        for (int p = 0; p < converted.size(); ++p)
            argv[static_cast<size_t>(p) + 1] = converted[p].data();
        qt_metacall(QMetaObject::InvokeMetaMethod, i, argv.data());
        return returnsBool ? boolResult : !stringResult.isEmpty();
    }
    qCWarning(lcCommands) << "unknown command or bad arguments:" << name << args;
    return false;
}
