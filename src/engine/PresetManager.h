// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QVector>

class AudioEngine;
class MasterBus;

class PresetManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int count READ count CONSTANT FINAL)
    Q_PROPERTY(int activePreset READ activePreset NOTIFY activePresetChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(qreal loadProgress READ loadProgress NOTIFY loadProgressChanged FINAL)
    Q_PROPERTY(int bindingsRevision READ bindingsRevision NOTIFY bindingsChanged FINAL)
    // Fundido de salida de los canales que cambian al cambiar de preset (s).
    // Los canales con la misma pista siguen sonando.
    Q_PROPERTY(double crossfadeSeconds READ crossfadeSeconds WRITE setCrossfadeSeconds NOTIFY
                   crossfadeSecondsChanged FINAL)
    // Una entrada por preset: { name, color, dirty }. dirty = cambios desde
    // la última vez que se guardó el proyecto.
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged FINAL)

public:
    static constexpr int k_PresetCount = 10;
    static constexpr double k_MaxCrossfadeSeconds = 10.0;
    // Fundido mínimo al soltar una voz que suena, para no oír un clic.
    static constexpr double k_MinReleaseFadeSeconds = 0.03;

    explicit PresetManager(AudioEngine* engine, MasterBus* masterBus, QObject* parent = nullptr);
    ~PresetManager() override = default;

    [[nodiscard]] int count() const;
    [[nodiscard]] int activePreset() const;
    [[nodiscard]] int bindingsRevision() const;
    [[nodiscard]] bool loading() const;
    [[nodiscard]] qreal loadProgress() const;
    [[nodiscard]] double crossfadeSeconds() const;
    void setCrossfadeSeconds(double seconds);

    // Todas las rutas de pista usadas en algún preset (para detectar las que
    // faltan al abrir un proyecto).
    [[nodiscard]] QStringList allTrackPaths() const;

    [[nodiscard]] QVariantList presets() const;
    [[nodiscard]] Q_INVOKABLE QString presetName(int index) const;
    // Volumen de un canal tal como está guardado en el preset (al activarlo o al
    // abrir el proyecto), sin los cambios en directo; −1 si no hay dato.
    [[nodiscard]] double storedVolume(int preset, int channel) const;
    [[nodiscard]] Q_INVOKABLE QColor presetColor(int index) const;
    [[nodiscard]] Q_INVOKABLE bool presetDirty(int index) const;
    void setPresetName(int index, const QString& name);
    void setPresetColor(int index, const QColor& color);
    // Tras guardar el proyecto: ningún preset tiene cambios pendientes.
    void markAllClean();
    [[nodiscard]] static QString defaultPresetName(int index);
    // Sustituye una ruta por otra en todos los presets y reasigna los canales
    // activos que la usaban (recolocar un archivo que faltaba).
    void replaceTrackPath(const QString& oldPath, const QString& newPath);

    Q_INVOKABLE void selectPreset(int index);

    [[nodiscard]] Q_INVOKABLE QString bindingsFor(const QString& filePath) const;

    // Pista y región de un canal en un preset (activo o no): {filePath,
    // durationSeconds, hasRegion, region{enabled, hasStart, start, hasEnd, end}}.
    // La usa el editor de flows para ofrecer «usar la región del canal».
    [[nodiscard]] Q_INVOKABLE QVariantMap channelInfo(int preset, int channel) const;

    Q_INVOKABLE void unbindTrackEverywhere(const QString& filePath);

    // --- Persistencia (usado por SessionManager) ---

    [[nodiscard]] QJsonObject toJson() const;

    void applyJson(const QJsonObject& root);

signals:
    void activePresetChanged();
    void bindingsChanged();
    void loadingChanged();
    void loadProgressChanged();
    void crossfadeSecondsChanged();
    void presetsChanged();

private:
    [[nodiscard]] QJsonObject captureScene() const;

    void applyScene(const QJsonObject& scene);

    void bumpBindings();

    void setLoading(bool loading);
    void setLoadProgress(qreal progress);

    void onChannelCountChanged();
    void wireChannelBindings();
    void markActiveDirty();
    void beginLoadTracking();
    void updateLoadTracking();

    AudioEngine* m_engine;
    MasterBus* m_masterBus;

    QVector<QJsonObject> m_scenes;
    int m_activeIndex { 0 };
    int m_bindingsRevision { 0 };
    bool m_loading { false };
    qreal m_loadProgress { 0.0 };
    double m_crossfadeSeconds { 0.0 };
    // Canales que estaban cargando al empezar el último cambio de escena.
    int m_loadTotal { 0 };
    bool m_tracking { false };

    struct PresetMeta
    {
        QString name;
        QColor color;
        bool dirty { false };
    };
    QVector<PresetMeta> m_meta;
    bool m_applying { false }; // aplicando una escena: no marca cambios
};
