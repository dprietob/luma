// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <limits>

#include "ChannelEffects.h"
#include "dsp/PeakMeter.h"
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
    // El mismo volumen en dB (−100 = silencio, hasta +6 dB).
    Q_PROPERTY(float volumeDb READ volumeDb WRITE setVolumeDb NOTIFY volumeChanged FINAL)
    Q_PROPERTY(float pan READ pan WRITE setPan NOTIFY panChanged FINAL)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged FINAL)
    Q_PROPERTY(bool solo READ solo WRITE setSolo NOTIFY soloChanged FINAL)
    Q_PROPERTY(bool pfl READ pfl WRITE setPfl NOTIFY pflChanged FINAL)
    // false si está en mute o si otro canal está en solo.
    Q_PROPERTY(bool audible READ audible NOTIFY audibleChanged FINAL)
    // Medidor en dBFS: pico del último tick, pico retenido y clip (0 dBFS).
    Q_PROPERTY(float peakDb READ peakDb NOTIFY meterChanged FINAL)
    Q_PROPERTY(float peakHoldDb READ peakHoldDb NOTIFY meterChanged FINAL)
    Q_PROPERTY(bool clipped READ clipped NOTIFY meterChanged FINAL)
    // Sonoridad integrada de la pista (NaN si no se conoce) y ganancia de
    // ajuste que aplica la normalización (0 dB si no está activa).
    Q_PROPERTY(double loudnessLufs READ loudnessLufs NOTIFY loudnessChanged FINAL)
    Q_PROPERTY(float trimDb READ trimDb NOTIFY loudnessChanged FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged FINAL)
    Q_PROPERTY(bool loop READ loop WRITE setLoop NOTIFY loopChanged FINAL)
    Q_PROPERTY(bool aux READ aux WRITE setAux NOTIFY auxChanged FINAL)
    // Bus de salida: 0 MAIN, 1 AUX, 2… salidas extra (aux = output == 1).
    Q_PROPERTY(int output READ output WRITE setOutput NOTIFY auxChanged FINAL)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY isPlayingChanged FINAL)
    Q_PROPERTY(bool isPaused READ isPaused NOTIFY isPausedChanged FINAL)
    Q_PROPERTY(int fadeSeconds READ fadeSeconds WRITE setFadeSeconds NOTIFY fadeSecondsChanged FINAL)
    Q_PROPERTY(int fadeMode READ fadeMode WRITE setFadeMode NOTIFY fadeModeChanged FINAL)
    Q_PROPERTY(float fadeMax READ fadeMax WRITE setFadeMax NOTIFY fadeMaxChanged FINAL)
    Q_PROPERTY(float fadeMin READ fadeMin WRITE setFadeMin NOTIFY fadeMinChanged FINAL)
    Q_PROPERTY(int fadeState READ fadeState NOTIFY fadeStateChanged FINAL)
    // Destino del fundido en curso (ganancia y dB) para marcarlo en el fader.
    Q_PROPERTY(float fadeTarget READ fadeTarget NOTIFY fadeStateChanged FINAL)
    Q_PROPERTY(float fadeTargetDb READ fadeTargetDb NOTIFY fadeStateChanged FINAL)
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
    [[nodiscard]] float fadeTarget() const;
    [[nodiscard]] float fadeTargetDb() const;
    [[nodiscard]] bool isFading() const;

    // --- IPannable ---
    void setPan(float pan) override;

    [[nodiscard]] float volumeDb() const;
    void setVolumeDb(float db);
    [[nodiscard]] bool muted() const;
    void setMuted(bool muted);
    [[nodiscard]] bool solo() const;
    void setSolo(bool solo);
    [[nodiscard]] bool pfl() const;
    void setPfl(bool pfl);
    [[nodiscard]] bool audible() const;
    // Lo fija AudioEngine según el solo de los demás canales.
    void setSoloSilenced(bool silenced);

    [[nodiscard]] float peakDb() const;
    [[nodiscard]] float peakHoldDb() const;
    [[nodiscard]] bool clipped() const;
    Q_INVOKABLE void resetClip();

    [[nodiscard]] double loudnessLufs() const;
    [[nodiscard]] float trimDb() const;
    // Lo fija AudioEngine: sonoridad medida y ajuste de normalización.
    void setLoudness(double lufs, float trimDb);

    // Arranque en la muestra exacta que decida el motor (flows). Si el canal
    // estaba sonando, no hace nada y devuelve false.
    bool armStart(int watchVoiceId, int mode, double seconds);
    void cancelArm();
    [[nodiscard]] bool isArmed() const;
    void onArmedStartFired();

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
    [[nodiscard]] int output() const;
    static constexpr int k_MaxOutputs = 8;
    // Bus guardado en un canal o escena: "output" o, en proyectos antiguos, "aux".
    [[nodiscard]] static int outputFromJson(const QJsonObject& o);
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
    void setOutput(int output);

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
    void mutedChanged();
    void soloChanged();
    void pflChanged();
    void audibleChanged();
    void meterChanged();
    void loudnessChanged();
    void armedStartFired();
    void errorOccurred(const QString& message);

private:
    void applyEffectiveVolume();
    void applyMute();
    void pushVoiceParams();
    void setPlaying(bool playing);
    void setFadeState(FadeState state);
    void setLoadState(LoadState state);
    void setLoadProgress(float progress);
    void clearVoice();
    void finishFade(bool completed);
    // Termina el estado de fundido sin tocar el motor (stop, reset, unbind).
    void dropFade();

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
    int m_output { 0 };
    bool m_isPlaying { false };
    bool m_isPaused { false };
    bool m_muted { false };
    bool m_solo { false };
    bool m_pfl { false };
    bool m_soloSilenced { false };
    bool m_armed { false };
    dsp::PeakMeter m_meter;
    double m_loudnessLufs { std::numeric_limits<double>::quiet_NaN() };
    float m_trimDb { 0.0f };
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
