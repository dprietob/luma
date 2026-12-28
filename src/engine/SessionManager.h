// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QObject>
#include <QString>

class AudioDeviceManager;
class FlowManager;
class CueList;
class AudioEngine;
class PresetManager;
class TrackLibrary;
class QJsonObject;

class SessionManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(qreal loadProgress READ loadProgress NOTIFY loadProgressChanged FINAL)

public:
    // Versión del formato del proyecto que escribe esta build. Los archivos sin
    // el campo "schemaVersion" son de Luma 1.0 (esquema 1).
    // 2 (Luma 2.0): cues, volúmenes hasta +6 dB (por encima de 1,0), mute y
    // solo por canal, nombre y color de los presets y sonoridad por pista.
    static constexpr int k_SchemaVersion = 2;

    explicit SessionManager(TrackLibrary* trackLibrary, PresetManager* presetManager,
                            QString sessionFilePath = {}, QObject* parent = nullptr);
    ~SessionManager() override = default;

    [[nodiscard]] qreal loadProgress() const;

    void setAudioDeviceManager(AudioDeviceManager* audioDevices);
    void setFlowManager(FlowManager* flowManager);
    void setCueList(CueList* cues);
    void setAudioEngine(AudioEngine* engine);

    void setFilePath(const QString& filePath);
    void setProjectDir(const QString& projectDir);

    Q_INVOKABLE bool save();
    // Escribe el proyecto en otro archivo (autoguardado) sin tocar el estado
    // de "cambios sin guardar".
    bool writeCopy(const QString& filePath);
    // El documento tal como se guardaría (rutas relativas al proyecto).
    [[nodiscard]] QByteArray serialize() const;

    Q_INVOKABLE bool load();

    [[nodiscard]] QString sessionFilePath() const;

    // Lleva un documento de cualquier esquema anterior al actual, paso a paso.
    // Devuelve false (y rellena errorOut) si el archivo es de un esquema más
    // nuevo que el que entiende esta build.
    [[nodiscard]] static bool migrateToCurrent(QJsonObject& root, QString* errorOut = nullptr);
    // Canales de un proyecto 1.0 con retardo o distorsión activos: la 2.0 ya no
    // tiene esos efectos (se avisa al abrirlo).
    [[nodiscard]] static QStringList removedEffectChannels(const QJsonObject& root);

signals:
    void errorOccurred(const QString& message);
    void loadProgressChanged();
    void saved();
    // Aviso al abrir (no es un error): p. ej. efectos de la 1.0 que ya no existen.
    void noticeOccurred(const QString& message);

private:
    [[nodiscard]] QJsonObject toJson() const;
    void applyJson(const QJsonObject& root);

    void setLoadProgress(qreal progress);

    void relativizeRoot(QJsonObject& root) const;
    void absolutizeRoot(QJsonObject& root) const;

    [[nodiscard]] static QString defaultSessionFilePath();

    TrackLibrary* m_trackLibrary;
    PresetManager* m_presetManager;
    AudioDeviceManager* m_audioDevices { nullptr };
    FlowManager* m_flowManager { nullptr };
    CueList* m_cues { nullptr };
    AudioEngine* m_engine { nullptr };
    QString m_filePath;
    QString m_projectDir;
    qreal m_loadProgress { 0.0 };
    bool m_loadingProject { false };
};
