// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

class QTimer;
class SessionManager;
class TrackLibrary;
class AppSettings;
class PresetManager;

class ProjectManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool hasProject READ hasProject NOTIFY projectChanged FINAL)
    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged FINAL)
    Q_PROPERTY(QString projectPath READ projectPath NOTIFY projectChanged FINAL)
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY recentProjectsChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    // Pistas del proyecto cuyo archivo no está en disco al abrirlo.
    Q_PROPERTY(QStringList missingTracks READ missingTracks NOTIFY missingTracksChanged FINAL)
    // Hay un autoguardado más reciente que el proyecto (cierre inesperado).
    Q_PROPERTY(bool recoveryAvailable READ recoveryAvailable NOTIFY recoveryAvailableChanged FINAL)
    // Última vez que el documento se escribió (guardado o autoguardado).
    // Último guardado del archivo del proyecto (manual, al cerrar o al crearlo).
    Q_PROPERTY(QDateTime lastSaved READ lastSaved NOTIFY lastSavedChanged FINAL)
    // Última copia de seguridad automática (archivo .autosave, cada 30 s).
    Q_PROPERTY(QDateTime lastBackup READ lastBackup NOTIFY lastBackupChanged FINAL)
    // Hay cambios que aún no están en el archivo del proyecto.
    Q_PROPERTY(bool unsavedChanges READ unsavedChanges NOTIFY unsavedChangesChanged FINAL)

public:
    ProjectManager(SessionManager* session, TrackLibrary* trackLibrary, AppSettings* settings,
                   QObject* parent = nullptr);

    [[nodiscard]] bool hasProject() const;
    [[nodiscard]] QString projectName() const;
    [[nodiscard]] QString projectPath() const;
    [[nodiscard]] QVariantList recentProjects() const;
    [[nodiscard]] bool loading() const;

    void setLoading(bool loading);
    void setPresetManager(PresetManager* presets);

    [[nodiscard]] QStringList missingTracks() const;
    // Sustituye una pista que falta por otro archivo (se copia al proyecto).
    static constexpr int k_AutosaveIntervalMs = 30000;
    static constexpr int k_ChangesCheckIntervalMs = 1000;

    [[nodiscard]] bool recoveryAvailable() const;
    [[nodiscard]] QDateTime lastSaved() const;
    [[nodiscard]] QDateTime lastBackup() const;
    [[nodiscard]] bool unsavedChanges() const;
    [[nodiscard]] QString autosavePath() const;
    // Carga el autoguardado en lugar del proyecto (queda sin guardar hasta
    // el siguiente guardado) o lo descarta.
    Q_INVOKABLE bool recoverAutosave();
    Q_INVOKABLE void discardAutosave();
    // Escribe el autoguardado si el documento ha cambiado (lo llama el
    // temporizador cada 30 s; público para las pruebas).
    bool autosaveNow();

    Q_INVOKABLE bool relocateTrack(const QString& oldPath, const QUrl& newFile);
    // Busca en una carpeta (y subcarpetas) archivos con el mismo nombre que
    // las pistas que faltan y los recoloca. Devuelve cuántas ha encontrado.
    Q_INVOKABLE int relocateFromFolder(const QUrl& folder);
    // Cierra el aviso sin recolocar (las rutas se conservan en el proyecto).
    Q_INVOKABLE void dismissMissingTracks();

    Q_INVOKABLE bool createProject(const QString& location, const QString& name);
    Q_INVOKABLE bool createProjectFromUrl(const QUrl& locationUrl, const QString& name);
    Q_INVOKABLE bool openProject(const QString& projectFile);
    Q_INVOKABLE bool openProjectFromUrl(const QUrl& url);
    Q_INVOKABLE void closeProject();
    Q_INVOKABLE bool save();
    Q_INVOKABLE void removeRecent(const QString& projectFile);

    bool openLastProject();

signals:
    void projectChanged();
    void recentProjectsChanged();
    void loadingChanged();
    void missingTracksChanged();
    void recoveryAvailableChanged();
    void lastSavedChanged();
    void lastBackupChanged();
    void unsavedChangesChanged();
    void errorOccurred(const QString& message);

private:
    void applyProject(const QString& projectFile);
    void pushRecent(const QString& projectFile);
    void refreshMissingTracks();
    bool relocatePath(const QString& oldPath, const QString& newFile);
    void setRecoveryAvailable(bool available);
    void removeAutosave();

    SessionManager* m_session;
    TrackLibrary* m_trackLibrary;
    AppSettings* m_settings;
    PresetManager* m_presets { nullptr };
    QStringList m_missingTracks;

    QString m_projectPath;
    QString m_projectDir;
    QString m_projectName;
    bool m_loading { false };
    bool m_recoveryAvailable { false };
    QTimer* m_autosaveTimer { nullptr };
    QByteArray m_lastWritten; // documento del último guardado o autoguardado
    QDateTime m_lastSaved;
    QDateTime m_lastBackup;
    QByteArray m_savedDoc; // documento que hay en el archivo del proyecto
    bool m_unsavedChanges { false };
    QTimer* m_changesTimer { nullptr };
    void markSaved();
    void markProjectClean();
    void checkUnsavedChanges();
};
