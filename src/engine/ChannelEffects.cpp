// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ChannelEffects.h"

#include "dsp/EffectTypes.h"
#include "interfaces/IAudioBackend.h"

#include <QJsonArray>
#include <QVariant>

#include <algorithm>

ChannelEffects::ChannelEffects(IAudioBackend* backend, QObject* parent)
    : QObject(parent)
    , m_backend(backend)
    , m_voiceId(IAudioBackend::k_InvalidVoice)
    , m_reverbEnabled(fx::k_ReverbEnabled)
    , m_reverbRoomSize(fx::k_ReverbRoomSize)
    , m_reverbDamping(fx::k_ReverbDamping)
    , m_reverbMix(fx::k_ReverbMix)
    , m_pitchEnabled(fx::k_PitchEnabled)
    , m_pitchSemitones(fx::k_PitchSemitones)
    , m_speedEnabled(fx::k_SpeedEnabled)
    , m_speedTempo(fx::k_SpeedTempo)
    , m_eqEnabled(fx::k_EqEnabled)
    , m_eqGains(fx::k_EqBandCount, fx::k_EqBandGain)
{}

bool ChannelEffects::reverbEnabled() const { return m_reverbEnabled; }
float ChannelEffects::reverbRoomSize() const { return m_reverbRoomSize; }
float ChannelEffects::reverbDamping() const { return m_reverbDamping; }
float ChannelEffects::reverbMix() const { return m_reverbMix; }
bool ChannelEffects::pitchEnabled() const { return m_pitchEnabled; }
float ChannelEffects::pitchSemitones() const { return m_pitchSemitones; }
bool ChannelEffects::speedEnabled() const { return m_speedEnabled; }
float ChannelEffects::speedTempo() const { return m_speedTempo; }
bool ChannelEffects::eqEnabled() const { return m_eqEnabled; }
float ChannelEffects::eqGainMax() const { return fx::k_EqGainMaxDb; }

QVariantList ChannelEffects::eqBands() const
{
    QVariantList list;
    list.reserve(m_eqGains.size());
    for (const float g : m_eqGains) list.append(g);
    return list;
}

QStringList ChannelEffects::eqBandLabels() const
{
    QStringList labels;
    labels.reserve(fx::k_EqBandCount);
    for (int b = 0; b < fx::k_EqBandCount; ++b) {
        const float f = fx::k_EqBandFreq[b];
        labels.append(f >= 1000.0f ? QStringLiteral("%1 kHz").arg(f / 1000.0)
                                   : QStringLiteral("%1 Hz").arg(static_cast<int>(f)));
    }
    return labels;
}

bool ChannelEffects::anyEnabled() const
{
    return m_reverbEnabled || m_pitchEnabled || m_speedEnabled;
}

// --- Reverb ---

void ChannelEffects::setReverbEnabled(bool enabled)
{
    if (m_reverbEnabled == enabled) return;
    m_reverbEnabled = enabled;
    pushReverb();
    emit reverbChanged();
    emit anyEnabledChanged();
}

void ChannelEffects::setReverbRoomSize(float value)
{
    const float v = std::clamp(value, 0.0f, 1.0f);
    if (qFuzzyCompare(m_reverbRoomSize, v)) return;
    m_reverbRoomSize = v;
    pushReverb();
    emit reverbChanged();
}

void ChannelEffects::setReverbDamping(float value)
{
    const float v = std::clamp(value, 0.0f, 1.0f);
    if (qFuzzyCompare(m_reverbDamping, v)) return;
    m_reverbDamping = v;
    pushReverb();
    emit reverbChanged();
}

void ChannelEffects::setReverbMix(float value)
{
    const float v = std::clamp(value, 0.0f, 1.0f);
    if (qFuzzyCompare(m_reverbMix, v)) return;
    m_reverbMix = v;
    pushReverb();
    emit reverbChanged();
}

// --- Pitch ---

void ChannelEffects::setPitchEnabled(bool enabled)
{
    if (m_pitchEnabled == enabled) return;
    m_pitchEnabled = enabled;
    pushPitch();
    emit pitchChanged();
    emit anyEnabledChanged();
}

void ChannelEffects::setPitchSemitones(float value)
{
    const float v = std::clamp(value, -fx::k_PitchSemitonesMax, fx::k_PitchSemitonesMax);
    if (qFuzzyCompare(m_pitchSemitones, v)) return;
    m_pitchSemitones = v;
    pushPitch();
    emit pitchChanged();
}

// --- Speed ---

void ChannelEffects::setSpeedEnabled(bool enabled)
{
    if (m_speedEnabled == enabled) return;
    m_speedEnabled = enabled;
    pushSpeed();
    emit speedChanged();
    emit anyEnabledChanged();
}

void ChannelEffects::setSpeedTempo(float value)
{
    const float v = std::clamp(value, fx::k_SpeedTempoMin, fx::k_SpeedTempoMax);
    if (qFuzzyCompare(m_speedTempo, v)) return;
    m_speedTempo = v;
    pushSpeed();
    emit speedChanged();
}

// --- EQ ---

void ChannelEffects::setEqEnabled(bool enabled)
{
    if (m_eqEnabled == enabled) return;
    m_eqEnabled = enabled;
    pushEq();
    emit eqChanged();
}

void ChannelEffects::setEqBandGain(int band, float db)
{
    if (band < 0 || band >= m_eqGains.size()) return;
    const float v = std::clamp(db, -fx::k_EqGainMaxDb, fx::k_EqGainMaxDb);
    if (qFuzzyCompare(m_eqGains[band], v)) return;
    m_eqGains[band] = v;
    pushEq();
    emit eqChanged();
}

// --- Reset a valores por defecto ---

void ChannelEffects::resetReverb()
{
    setReverbEnabled(fx::k_ReverbEnabled);
    setReverbRoomSize(fx::k_ReverbRoomSize);
    setReverbDamping(fx::k_ReverbDamping);
    setReverbMix(fx::k_ReverbMix);
}

void ChannelEffects::resetPitch()
{
    setPitchEnabled(fx::k_PitchEnabled);
    setPitchSemitones(fx::k_PitchSemitones);
}

void ChannelEffects::resetSpeed()
{
    setSpeedEnabled(fx::k_SpeedEnabled);
    setSpeedTempo(fx::k_SpeedTempo);
}

void ChannelEffects::resetEq()
{
    setEqEnabled(fx::k_EqEnabled);
    for (int b = 0; b < m_eqGains.size(); ++b) setEqBandGain(b, fx::k_EqBandGain);
}

QStringList ChannelEffects::defaultChainOrder()
{
    return { QStringLiteral("eq"), QStringLiteral("reverb") };
}

QStringList ChannelEffects::chainOrder() const { return m_chainOrder; }

void ChannelEffects::setChainOrder(const QStringList& order)
{
    // Solo una permutación completa de las etapas.
    QStringList sorted = order;
    sorted.sort();
    QStringList expected = defaultChainOrder();
    expected.sort();
    if (sorted != expected || order == m_chainOrder) return;
    m_chainOrder = order;
    pushChainOrder();
    emit chainOrderChanged();
}

void ChannelEffects::pushChainOrder() const
{
    if (!m_backend || m_voiceId == IAudioBackend::k_InvalidVoice) return;
    const QStringList names = defaultChainOrder(); // índice = fx::Stage
    QList<int> order;
    for (const QString& n : m_chainOrder) order.append(static_cast<int>(names.indexOf(n)));
    m_backend->setVoiceFxOrder(m_voiceId, order);
}

void ChannelEffects::resetAll()
{
    setChainOrder(defaultChainOrder());
    resetReverb();
    resetPitch();
    resetSpeed();
    resetEq();
}

// --- Enrutado al backend ---

void ChannelEffects::setVoiceId(int voiceId)
{
    m_voiceId = voiceId;
    reapply();
}

void ChannelEffects::reapply() const
{
    pushReverb();
    pushPitch();
    pushSpeed();
    pushEq();
    pushChainOrder();
}

QJsonObject ChannelEffects::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("reverbEnabled")] = m_reverbEnabled;
    o[QStringLiteral("reverbRoomSize")] = m_reverbRoomSize;
    o[QStringLiteral("reverbDamping")] = m_reverbDamping;
    o[QStringLiteral("reverbMix")] = m_reverbMix;
    o[QStringLiteral("pitchEnabled")] = m_pitchEnabled;
    o[QStringLiteral("pitchSemitones")] = m_pitchSemitones;
    o[QStringLiteral("speedEnabled")] = m_speedEnabled;
    o[QStringLiteral("speedTempo")] = m_speedTempo;
    o[QStringLiteral("eqEnabled")] = m_eqEnabled;
    QJsonArray eqBands;
    for (const float g : m_eqGains) eqBands.append(static_cast<double>(g));
    o[QStringLiteral("eqBands")] = eqBands;
    o[QStringLiteral("chainOrder")] = QJsonArray::fromStringList(m_chainOrder);
    return o;
}

void ChannelEffects::applyJson(const QJsonObject& o)
{
    setReverbEnabled(o.value(QStringLiteral("reverbEnabled")).toBool(fx::k_ReverbEnabled));
    setReverbRoomSize(static_cast<float>(
        o.value(QStringLiteral("reverbRoomSize")).toDouble(fx::k_ReverbRoomSize)));
    setReverbDamping(
        static_cast<float>(o.value(QStringLiteral("reverbDamping")).toDouble(fx::k_ReverbDamping)));
    setReverbMix(
        static_cast<float>(o.value(QStringLiteral("reverbMix")).toDouble(fx::k_ReverbMix)));
    setPitchEnabled(o.value(QStringLiteral("pitchEnabled")).toBool(fx::k_PitchEnabled));
    setPitchSemitones(static_cast<float>(
        o.value(QStringLiteral("pitchSemitones")).toDouble(fx::k_PitchSemitones)));
    setSpeedEnabled(o.value(QStringLiteral("speedEnabled")).toBool(fx::k_SpeedEnabled));
    setSpeedTempo(
        static_cast<float>(o.value(QStringLiteral("speedTempo")).toDouble(fx::k_SpeedTempo)));
    setEqEnabled(o.value(QStringLiteral("eqEnabled")).toBool(fx::k_EqEnabled));
    const QJsonArray eqBands = o.value(QStringLiteral("eqBands")).toArray();
    for (int b = 0; b < fx::k_EqBandCount; ++b)
        setEqBandGain(b, static_cast<float>(b < eqBands.size()
                                                ? eqBands.at(b).toDouble(fx::k_EqBandGain)
                                                : fx::k_EqBandGain));
    // Se ignoran etapas que ya no existen (versiones de desarrollo con distorsión y
    // retardo) y se completan las que falten en su orden por defecto.
    const QStringList known = defaultChainOrder();
    QStringList order;
    for (const QJsonValue& v : o.value(QStringLiteral("chainOrder")).toArray()) {
        const QString name = v.toString();
        if (known.contains(name) && !order.contains(name)) order << name;
    }
    for (const QString& name : known)
        if (!order.contains(name)) order << name;
    setChainOrder(order);
}

void ChannelEffects::pushReverb() const
{
    if (!m_backend || m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoiceReverb(m_voiceId, m_reverbEnabled, m_reverbRoomSize, m_reverbDamping,
                              m_reverbMix);
}

void ChannelEffects::pushPitch() const
{
    if (!m_backend || m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoicePitch(m_voiceId, m_pitchEnabled, m_pitchSemitones);
}

void ChannelEffects::pushSpeed() const
{
    if (!m_backend || m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoiceSpeed(m_voiceId, m_speedEnabled, m_speedTempo);
}

void ChannelEffects::pushEq() const
{
    if (!m_backend || m_voiceId == IAudioBackend::k_InvalidVoice) return;
    m_backend->setVoiceEq(m_voiceId, m_eqEnabled, m_eqGains);
}
