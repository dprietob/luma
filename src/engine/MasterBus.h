// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QObject>

#include "dsp/PeakMeter.h"

class IAudioBackend;

class MasterBus final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(float channelMasterVolume READ channelMasterVolume WRITE setChannelMasterVolume NOTIFY channelMasterVolumeChanged FINAL)
    Q_PROPERTY(float channelMasterVolumeDb READ channelMasterVolumeDb WRITE
                   setChannelMasterVolumeDb NOTIFY channelMasterVolumeChanged FINAL)
    Q_PROPERTY(float masterVuLeft READ masterVuLeft NOTIFY masterVuChanged FINAL)
    // Medidor del bus en dBFS (antes del limitador: clip = el limitador actúa).
    Q_PROPERTY(float peakDb READ peakDb NOTIFY meterChanged FINAL)
    Q_PROPERTY(float peakHoldDb READ peakHoldDb NOTIFY meterChanged FINAL)
    Q_PROPERTY(bool clipped READ clipped NOTIFY meterChanged FINAL)
    // Sonoridad a corto plazo (3 s) de la salida principal, en LUFS.
    Q_PROPERTY(float shortTermLufs READ shortTermLufs NOTIFY shortTermLufsChanged FINAL)
    Q_PROPERTY(float masterVuRight READ masterVuRight NOTIFY masterVuChanged FINAL)
    // Reducción de ganancia del limitador del master en dB (0 = no actúa).
    Q_PROPERTY(float limiterReductionDb READ limiterReductionDb NOTIFY limiterReductionChanged FINAL)

public:
    explicit MasterBus(IAudioBackend* backend, QObject* parent = nullptr);
    ~MasterBus() override = default;

    [[nodiscard]] float channelMasterVolume() const;
    [[nodiscard]] float masterVuLeft() const;
    [[nodiscard]] float masterVuRight() const;
    [[nodiscard]] float limiterReductionDb() const;

    void setChannelMasterVolume(float volume);
    [[nodiscard]] float channelMasterVolumeDb() const;
    void setChannelMasterVolumeDb(float db);
    [[nodiscard]] float peakDb() const;
    [[nodiscard]] float peakHoldDb() const;
    [[nodiscard]] bool clipped() const;
    Q_INVOKABLE void resetClip();
    [[nodiscard]] float shortTermLufs() const;
    void updateShortTermLoudness(float lufs);
    void updateMasterVu(float left, float right);
    void updateLimiterReduction(float reductionDb);

signals:
    void channelMasterVolumeChanged();
    void masterVuChanged();
    void limiterReductionChanged();
    void meterChanged();
    void shortTermLufsChanged();

private:
    IAudioBackend* m_backend;

    float m_channelMasterVolume { 0.85f };
    float m_masterVuLeft { 0.0f };
    float m_masterVuRight { 0.0f };
    float m_limiterReductionDb { 0.0f };
    dsp::PeakMeter m_meter;
    float m_shortTermLufs { -70.0f };
};
