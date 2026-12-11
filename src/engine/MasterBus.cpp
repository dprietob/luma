// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "MasterBus.h"

#include "interfaces/IAudioBackend.h"

#include <QtGlobal>

#include <algorithm>

MasterBus::MasterBus(IAudioBackend* backend, QObject* parent)
    : QObject(parent)
    , m_backend(backend)
{
    Q_ASSERT_X(m_backend != nullptr, "MasterBus", "backend must be injected");
    m_backend->setChannelMasterVolume(m_channelMasterVolume);
}

float MasterBus::channelMasterVolume() const { return m_channelMasterVolume; }
float MasterBus::masterVuLeft() const { return m_masterVuLeft; }
float MasterBus::masterVuRight() const { return m_masterVuRight; }
float MasterBus::limiterReductionDb() const { return m_limiterReductionDb; }

void MasterBus::updateLimiterReduction(float reductionDb)
{
    const float v = std::min(0.0f, reductionDb);
    if (qFuzzyCompare(1.0f + m_limiterReductionDb, 1.0f + v)) return;
    m_limiterReductionDb = v;
    emit limiterReductionChanged();
}

void MasterBus::setChannelMasterVolume(float volume)
{
    const float clamped = std::clamp(volume, 0.0f, dsp::maxFaderGain());
    if (qFuzzyCompare(m_channelMasterVolume, clamped)) return;
    m_channelMasterVolume = clamped;
    m_backend->setChannelMasterVolume(m_channelMasterVolume);
    emit channelMasterVolumeChanged();
}

float MasterBus::channelMasterVolumeDb() const { return dsp::gainToDb(m_channelMasterVolume); }

void MasterBus::setChannelMasterVolumeDb(float db) { setChannelMasterVolume(dsp::dbToGain(db)); }

float MasterBus::peakDb() const { return m_meter.peakDb(); }
float MasterBus::peakHoldDb() const { return m_meter.holdDb(); }
bool MasterBus::clipped() const { return m_meter.clipped(); }

void MasterBus::resetClip()
{
    if (m_meter.resetClip()) emit meterChanged();
}

float MasterBus::shortTermLufs() const { return m_shortTermLufs; }

void MasterBus::updateShortTermLoudness(float lufs)
{
    const float clamped = std::max(-70.0f, lufs);
    if (qFuzzyCompare(m_shortTermLufs, clamped)) return;
    m_shortTermLufs = clamped;
    emit shortTermLufsChanged();
}

void MasterBus::updateMasterVu(float left, float right)
{
    if (m_meter.update(std::max(0.0f, left), std::max(0.0f, right))) emit meterChanged();
    const float l = std::clamp(left, 0.0f, 1.0f);
    const float r = std::clamp(right, 0.0f, 1.0f);
    if (qFuzzyCompare(m_masterVuLeft, l) && qFuzzyCompare(m_masterVuRight, r)) return;
    m_masterVuLeft = l;
    m_masterVuRight = r;
    emit masterVuChanged();
}
