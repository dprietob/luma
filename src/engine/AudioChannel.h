// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include "ChannelEffects.h"
#include "TrackTimeline.h"
#include "interfaces/IPlayable.h"
#include "interfaces/IPannable.h"

class IAudioBackend;

class AudioChannel final : public QObject, public IPlayable, public IPannable
{
    Q_OBJECT

    Q_PROPERTY(int id READ id CONSTANT FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged FINAL)
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged FINAL)
    Q_PROPERTY(bool hasTrack READ hasTrack NOTIFY hasTrackChanged FINAL)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged FINAL)
    Q_PROPERTY(float pan READ pan WRITE setPan NOTIFY panChanged FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged FINAL)
    Q_PROPERTY(bool loop READ loop WRITE setLoop NOTIFY loopChanged FINAL)
    Q_PROPERTY(bool aux READ aux WRITE setAux NOTIFY auxChanged FINAL)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY isPlayingChanged FINAL)
    Q_PROPERTY(bool isPaused READ isPaused NOTIFY isPausedChanged FINAL)
    Q_PROPERTY(int fadeSeconds READ fadeSeconds WRITE setFadeSeconds NOTIFY fadeSecondsChanged FINAL)
    Q_PROPERTY(int fadeMode READ fadeMode WRITE setFadeMode NOTIFY fadeModeChanged FINAL)
    Q_PROPERTY(float fadeMax READ fadeMax WRITE setFadeMax NOTIFY fadeMaxChanged FINAL)
    Q_PROPERTY(float fadeMin READ fadeMin WRITE setFadeMin NOTIFY fadeMinChanged FINAL)
    Q_PROPERTY(int fadeState READ fadeState NOTIFY fadeStateChanged FINAL)
    Q_PROPERTY(int loadState READ loadState NOTIFY loadStateChanged FINAL)
    Q_PROPERTY(float loadProgress READ loadProgress NOTIFY loadProgressChanged FINAL)
    Q_PROPERTY(float vuLeft READ vuLeft NOTIFY vuLevelChanged FINAL)
    Q_PROPERTY(float vuRight READ vuRight NOTIFY vuLevelChanged FINAL)
    Q_PROPERTY(float progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(ChannelEffects* effects READ effects CONSTANT FINAL)
    Q_PROPERTY(TrackTimeline* timeline READ timeline CONSTANT FINAL)

public:
    enum FadeState : int { FadeNone = 0, FadeIn = 1, FadeOut = 2 };
    Q_ENUM(FadeState)
    // Estado de la pista: sin pista, cargando en segundo plano, lista o con
    // error (archivo que falta o que no se puede decodificar). Con error se
    // conserva la ruta para no perderla al guardar y poder recolocarla.
    enum LoadState : int { LoadEmpty = 0, LoadLoading = 1, LoadReady = 2, LoadError = 3 };
    Q_ENUM(LoadState)

    explicit AudioChannel(int id, IAudioBackend* backend, QObject* parent = nullptr);
    ~AudioChannel() override;

    // --- IPlayable ---
    void play() override;
    void stop() override;
    void setVolume(float volume) override;
    [[nodiscard]] bool isPlaying() const override;

    void pause();

    // --- Fundidos (los ejecuta el motor de audio, muestra a muestra) ---
    // Fundido de entrada hasta fadeMax; si el canal no suena, lo arranca.
    Q_INVOKABLE void fadeIn();
    // Fundido de salida hasta fadeMin; si fadeMin es 0, pausa al terminar.
    Q_INVOKABLE void fadeOut();
    // Detiene el fundido en curso en el volumen que tenga en ese momento.
    Q_INVOKABLE void cancelFade();
    // Fundido genérico (lo usan los flows).
    void fadeTo(float target, double seconds, int mode, bool pauseAtEnd, FadeState state = FadeIn);
    [[nodiscard]] int fadeState() const;
    [[nodiscard]] bool isFading() const;

    // --- IPannable ---
    void setPan(float pan) override;

    [[nodiscard]] static QString defaultName(int id);
    [[nodiscard]] static QColor defaultColor();

    // --- Getters ---
    [[nodiscard]] int id() const;
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString filePath() const;
    [[nodiscard]] bool hasTrack() const;
    [[nodiscard]] float volume() const;
    [[nodiscard]] float pan() const;
    [[nodiscard]] QColor color() const;
    [[nodiscard]] bool loop() const;
    [[nodiscard]] bool aux() const;
    [[nodiscard]] bool isPaused() const;
    [[nodiscard]] int fadeSeconds() const;
    [[nodiscard]] int fadeMode() const;
    [[nodiscard]] float fadeMax() const;
    [[nodiscard]] float fadeMin() const;
    [[nodiscard]] float vuLeft() const;
    [[nodiscard]] float vuRight() const;
    [[nodiscard]] float progress() const;
    [[nodiscard]] ChannelEffects* effects() const;
    [[nodiscard]] TrackTimeline* timeline() const;

    void setName(const QString& name);
    void setColor(const QColor& color);
    void setFadeSeconds(int seconds);
    void setFadeMode(int mode);
    void setFadeMax(float value);
    void setFadeMin(float value);
    void setLoop(bool loop);
    void setAux(bool aux);

    [[nodiscard]] int voiceId() const;

    // Asigna la pista y la carga en segundo plano. Devuelve false si el archivo
    // no existe (el canal queda en LoadError con la ruta conservada).
    [[nodiscard]] bool bindTrack(const QString& filePath);
    void unbindTrack();
    // Suelta la voz actual fundiéndola a silencio en `fadeSeconds` (cambio de
    // preset) y deja el canal sin pista.
    void detachVoice(double fadeSeconds);

    [[nodiscard]] int loadState() const;
    [[nodiscard]] float loadProgress() const;
    [[nodiscard]] bool isReady() const;

    void reset();
    void releaseAudio();

    void setPlayhead(double seconds);
    [[nodiscard]] QJsonObject captureState() const;
    void restoreState(const QJsonObject& state, bool restoreTransport);

    void updateVuLevel(float left, float right);

    void updateProgress(float progress);

    // Avisos del motor (los encamina AudioEngine por id de voz).
    void updateVolumeFromEngine(float volume);
    void onEngineRampFinished();
    void onVoiceReady();
    void onVoiceFailed(const QString& error);
    void onVoiceLoadProgress(float progress);

    void resetTransport();

signals:
    void nameChanged();
    void filePathChanged();
    void hasTrackChanged();
    void volumeChanged();
    void panChanged();
    void colorChanged();
    void fadeSecondsChanged();
    void fadeModeChanged();
    void fadeMaxChanged();
    void fadeMinChanged();
    void loopChanged();
    void auxChanged();
    void isPlayingChanged();
    void isPausedChanged();
    void vuLevelChanged();
    void progressChanged();
    void fadeStateChanged();
    void loadStateChanged();
    void loadProgressChanged();
    // Fin de un fundido: completed es false si se interrumpió (fader, stop,
    // cambio de preset).
    void fadeFinished(bool completed);
    void errorOccurred(const QString& message);

private:
    void applyEffectiveVolume();
    void setPlaying(bool playing);
    void setFadeState(FadeState state);
    void setLoadState(LoadState state);
    void setLoadProgress(float progress);
    void clearVoice();
    void finishFade(bool completed);
    // Termina el estado de fundido sin tocar el motor (stop, reset, unbind).
    void dropFade();

    static constexpr float k_MaxVolume = 1.0f;
    static constexpr float k_DefaultVolume = 0.8f;
    static constexpr int k_DefaultFadeSeconds = 2;

    const int m_id;
    IAudioBackend* m_backend;
    ChannelEffects* m_effects { nullptr };
    TrackTimeline* m_timeline { nullptr };
    int m_voiceId { -1 };

    QString m_name;
    QString m_filePath;
    QColor m_color { defaultColor() };
    float m_volume { 0.8f };
    float m_pan { 0.0f };
    bool m_loop { false };
    bool m_aux { false };
    bool m_isPlaying { false };
    bool m_isPaused { false };
    float m_vuLeft { 0.0f };
    float m_vuRight { 0.0f };
    float m_progress { 0.0f };
    int m_fadeSeconds { 2 };
    int m_fadeMode { 0 };
    float m_fadeMax { 1.0f };
    float m_fadeMin { 0.0f };

    LoadState m_loadState { LoadEmpty };
    float m_loadProgress { 0.0f };
    FadeState m_fadeState { FadeNone };
    float m_fadeTarget { 0.0f };
    bool m_fadePauseAtEnd { false };
    // Red de seguridad: si el motor no confirma el final del fundido (sin
    // dispositivo de audio, por ejemplo), se da por terminado al expirar.
    QTimer m_fadeWatchdog;
    static constexpr int k_FadeWatchdogMarginMs = 1000;
};
