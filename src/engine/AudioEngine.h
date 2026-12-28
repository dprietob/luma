// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QQmlListProperty>
#include <QString>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVector>

#include "AudioChannel.h"
#include "MasterBus.h"
#include "TrackLibrary.h"

#include "interfaces/IAudioBackend.h"

class QTimer;

class AudioEngine final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QQmlListProperty<AudioChannel> channels READ channels NOTIFY channelsChanged FINAL)
    Q_PROPERTY(bool warming READ warming NOTIFY warmingChanged FINAL)
    Q_PROPERTY(int channelCount READ channelCount WRITE setChannelCount NOTIFY channelCountChanged FINAL)
    Q_PROPERTY(bool gridMode READ gridMode WRITE setGridMode NOTIFY gridModeChanged FINAL)
    Q_PROPERTY(MasterBus* masterBus READ masterBus CONSTANT FINAL)
    Q_PROPERTY(TrackLibrary* trackLibrary READ trackLibrary CONSTANT FINAL)
    // Algún canal está en solo (los demás quedan silenciados).
    Q_PROPERTY(bool anySolo READ anySolo NOTIFY anySoloChanged FINAL)
    // Estado de la salida (se refresca cada segundo).
    Q_PROPERTY(bool audioRunning READ audioRunning NOTIFY audioStatusChanged FINAL)
    Q_PROPERTY(QString audioDevice READ audioDevice NOTIFY audioStatusChanged FINAL)
    Q_PROPERTY(double sampleRate READ sampleRate NOTIFY audioStatusChanged FINAL)
    Q_PROPERTY(double latencyMs READ latencyMs NOTIFY audioStatusChanged FINAL)
    Q_PROPERTY(int glitches READ glitches NOTIFY audioStatusChanged FINAL)
    // Preescucha de una pista de la biblioteca por la salida de PFL.
    Q_PROPERTY(QString previewPath READ previewPath NOTIFY previewChanged FINAL)
    // Sonoridad objetivo de la normalización por pista (LUFS).
    Q_PROPERTY(double loudnessTarget READ loudnessTarget WRITE setLoudnessTarget NOTIFY
                   loudnessTargetChanged FINAL)
    // Ley de panorama del proyecto: 0 potencia constante (2.0), 1 balance
    // (Luma 1.0; la conservan los proyectos de la 1.0 para sonar igual).
    Q_PROPERTY(int panLaw READ panLaw WRITE setPanLaw NOTIFY panLawChanged FINAL)

public:
    static constexpr int k_DefaultChannelCount = 12;
    static constexpr int k_MinChannelCount = 1;
    static constexpr int k_MaxChannelCount = 40;
    static constexpr double k_DefaultLoudnessTarget = -18.0;
    static constexpr float k_MaxTrimBoostDb = 12.0f;
    static constexpr float k_MaxTrimCutDb = -24.0f;

    AudioEngine(IAudioBackend* backend, MasterBus* masterBus, TrackLibrary* trackLibrary,
                QObject* parent = nullptr);
    ~AudioEngine() override;

    [[nodiscard]] QQmlListProperty<AudioChannel> channels();
    [[nodiscard]] MasterBus* masterBus() const;
    [[nodiscard]] TrackLibrary* trackLibrary() const;

    [[nodiscard]] Q_INVOKABLE AudioChannel* channelAt(int id) const;

    [[nodiscard]] int channelCount() const;
    void setChannelCount(int count);

    // --- Control de canales (PROJECT.md §3.2) ---
    Q_INVOKABLE void playChannel(int id);
    Q_INVOKABLE void stopChannel(int id);
    Q_INVOKABLE void pauseChannel(int id);
    Q_INVOKABLE void setVolume(int id, float volume);
    Q_INVOKABLE void setPan(int id, float pan);
    Q_INVOKABLE bool bindTrack(int channelId, const QString& filePath);
    Q_INVOKABLE bool bindTrackFromUrl(int channelId, const QUrl& url);
    Q_INVOKABLE void unbindChannel(int id);
    Q_INVOKABLE void resetChannelColor(int id);

    [[nodiscard]] Q_INVOKABLE QVariantList channelOrder() const;
    Q_INVOKABLE void setChannelOrder(const QVariantList& order);

    [[nodiscard]] bool gridMode() const;
    void setGridMode(bool gridMode);

    // --- Control global ---
    Q_INVOKABLE void panic();
    Q_INVOKABLE void stopAll();
    Q_INVOKABLE void warmTrackCache();

    [[nodiscard]] bool warming() const;

    [[nodiscard]] bool anySolo() const;

    [[nodiscard]] bool audioRunning() const;
    [[nodiscard]] QString audioDevice() const;
    [[nodiscard]] double sampleRate() const;
    [[nodiscard]] double latencyMs() const;
    [[nodiscard]] int glitches() const;
    Q_INVOKABLE void refreshAudioStatus();

    // La preescucha usa una voz propia en mute con PFL: solo suena por la
    // salida AUX (auriculares), nunca por la principal.
    bool previewTrack(const QString& filePath);
    void stopPreview();
    [[nodiscard]] QString previewPath() const;
    // Canales en el orden en que se muestran (para navegar con el teclado).
    [[nodiscard]] QList<int> visibleOrder() const;
    [[nodiscard]] double loudnessTarget() const;
    [[nodiscard]] int panLaw() const { return m_panLaw; }
    void setPanLaw(int law);
    void setLoudnessTarget(double lufs);
    // Ajuste que aplica la normalización a una pista (0 si no procede).
    [[nodiscard]] float trimFor(const QString& filePath) const;

signals:
    void vuLevelChanged(int id, float left, float right);
    void gridModeChanged();
    void channelsChanged();
    void channelCountChanged();
    void panicRequested();
    void warmingChanged();
    void anySoloChanged();
    void audioStatusChanged();
    void previewChanged();
    void loudnessTargetChanged();
    void panLawChanged();
    void errorOccurred(const QString& message);

private slots:
    void onBackendVuLevel(int voiceId, float left, float right);
    void onBackendVoicePosition(int voiceId, float position);
    void onBackendVoiceFinished(int voiceId);
    void onBackendVoiceVolume(int voiceId, float volume);
    void onBackendVoiceRampFinished(int voiceId);
    void onBackendVoiceReady(int voiceId);
    void onBackendVoiceFailed(int voiceId, const QString& error);
    void onBackendVoiceLoadProgress(int voiceId, float progress);
    void onBackendPreloadFinished(const QString& filePath, bool ok);

private:
    [[nodiscard]] bool isValidChannel(int id) const;
    [[nodiscard]] AudioChannel* channelForVoice(int voiceId) const;
    void normalizeChannelOrder();
    void updateSolo();
    void applyLoudness(AudioChannel* channel);
    void applyLoudnessFor(const QString& filePath);

    static qsizetype channelListCount(QQmlListProperty<AudioChannel>* list);
    static AudioChannel* channelAtIndex(QQmlListProperty<AudioChannel>* list, qsizetype i);

    IAudioBackend* m_backend;
    MasterBus* m_masterBus;
    TrackLibrary* m_trackLibrary;

    QVector<AudioChannel*> m_channels;
    QList<int> m_channelOrder;
    int m_channelCount { k_DefaultChannelCount };
    bool m_gridMode { false };

    QSet<QString> m_warmPending;
    bool m_warming { false };
    bool m_anySolo { false };
    AudioStreamStatus m_status;
    QTimer* m_statusTimer { nullptr };
    int m_previewVoice { -1 };
    QString m_previewPath;
    double m_loudnessTarget { k_DefaultLoudnessTarget };
    int m_panLaw { 0 };
};
