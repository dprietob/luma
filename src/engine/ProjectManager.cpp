// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ProjectManager.h"

#include "PresetManager.h"
#include "ProjectPackage.h"

#include "AppSettings.h"
#include "SessionManager.h"
#include "TrackLibrary.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QThread>
#include <QTimer>

Q_LOGGING_CATEGORY(lcProject, "luma.project")

namespace {
constexpr char k_Extension[] = "luma";
constexpr char k_TrackDir[] = "tracklist";
constexpr int k_MaxRecent = 12;
}

ProjectManager::ProjectManager(SessionManager* session, TrackLibrary* trackLibrary,
                               AppSettings* settings, QObject* parent)
    : QObject(parent)
    , m_session(session)
    , m_trackLibrary(trackLibrary)
    , m_settings(settings)
{
    Q_ASSERT_X(m_session && m_trackLibrary && m_settings, "ProjectManager",
               "dependencies must be injected");
    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setInterval(k_AutosaveIntervalMs);
    connect(m_autosaveTimer, &QTimer::timeout, this, &ProjectManager::autosaveNow);
    // Comprobación ligera de cambios sin guardar (compara el documento en memoria
    // con el del archivo).
    m_changesTimer = new QTimer(this);
    m_changesTimer->setInterval(k_ChangesCheckIntervalMs);
    connect(m_changesTimer, &QTimer::timeout, this, &ProjectManager::checkUnsavedChanges);
    emit recentProjectsChanged();
}

ProjectManager::~ProjectManager()
{
    // Un paquete a medias se cancela: QSaveFile descarta el archivo temporal.
    if (m_packageThread) {
        m_packageCancel.store(true);
        m_packageThread->wait();
        delete m_packageThread;
    }
}

bool ProjectManager::hasProject() const { return !m_projectPath.isEmpty(); }
bool ProjectManager::loading() const { return m_loading; }

void ProjectManager::setLoading(bool loading)
{
    if (m_loading == loading) return;
    m_loading = loading;
    emit loadingChanged();
}
QString ProjectManager::projectName() const { return m_projectName; }
QString ProjectManager::projectPath() const { return m_projectPath; }

QVariantList ProjectManager::recentProjects() const
{
    QVariantList list;
    for (const QString& path : m_settings->recentProjects()) {
        QVariantMap entry;
        entry[QStringLiteral("name")] = QFileInfo(path).completeBaseName();
        entry[QStringLiteral("path")] = path;
        list.append(entry);
    }
    return list;
}

void ProjectManager::applyProject(const QString& projectFile)
{
    const QFileInfo info(projectFile);
    m_projectPath = info.absoluteFilePath();
    m_projectDir = info.absolutePath();
    m_projectName = info.completeBaseName();
    m_session->setFilePath(m_projectPath);
    m_session->setProjectDir(m_projectDir);
    m_trackLibrary->setTrackDir(QDir(m_projectDir).absoluteFilePath(QLatin1String(k_TrackDir)));
}

bool ProjectManager::createProject(const QString& location, const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || location.isEmpty()) {
        emit errorOccurred(tr("A project name and location are required."));
        return false;
    }

    QDir base(location);
    const QString projectDir = base.absoluteFilePath(trimmed);
    const QString projectFile =
        QDir(projectDir)
            .absoluteFilePath(QStringLiteral("%1.%2").arg(trimmed, QLatin1String(k_Extension)));

    if (QFileInfo::exists(projectFile)) {
        emit errorOccurred(tr("A project already exists at: %1").arg(projectDir));
        return false;
    }
    if (!QDir().mkpath(QDir(projectDir).absoluteFilePath(QLatin1String(k_TrackDir)))) {
        emit errorOccurred(tr("Could not create the project directory: %1").arg(projectDir));
        return false;
    }

    applyProject(projectFile);
    emit projectChanged();
    if (!m_session->save()) return false;

    pushRecent(m_projectPath);
    m_settings->setLastProject(m_projectPath);
    qCInfo(lcProject) << "created project" << m_projectPath;
    m_lastWritten = m_session->serialize();
    markProjectClean();
    setRecoveryAvailable(false);
    m_autosaveTimer->start();
    return true;
}

bool ProjectManager::createProjectFromUrl(const QUrl& locationUrl, const QString& name)
{
    if (!locationUrl.isLocalFile()) {
        emit errorOccurred(tr("Only local locations are supported."));
        return false;
    }
    return createProject(locationUrl.toLocalFile(), name);
}

bool ProjectManager::openProject(const QString& projectFile)
{
    if (!QFileInfo::exists(projectFile)) {
        setLoading(false);
        emit errorOccurred(tr("Project not found: %1").arg(projectFile));
        removeRecent(QFileInfo(projectFile).absoluteFilePath());
        return false;
    }

    setLoading(true);
    applyProject(projectFile);
    if (!m_session->load()) {
        setLoading(false);
        emit errorOccurred(tr("Could not open the project: %1").arg(projectFile));
        return false;
    }

    emit projectChanged();
    pushRecent(m_projectPath);
    m_settings->setLastProject(m_projectPath);
    qCInfo(lcProject) << "opened project" << m_projectPath;
    setLoading(false);
    refreshMissingTracks();

    // Un autoguardado más nuevo que el proyecto indica que Luma se cerró sin
    // guardar (fallo, corte de luz): se ofrece recuperarlo.
    m_lastWritten = m_session->serialize();
    markProjectClean();
    m_lastSaved = QFileInfo(m_projectPath).lastModified();
    emit lastSavedChanged();
    const QFileInfo autosave(autosavePath());
    setRecoveryAvailable(autosave.exists() &&
                         autosave.lastModified() > QFileInfo(m_projectPath).lastModified());
    if (m_recoveryAvailable) qCWarning(lcProject) << "newer autosave found:" << autosave.filePath();
    m_autosaveTimer->start();
    return true;
}

// --- Autoguardado ---

bool ProjectManager::recoveryAvailable() const { return m_recoveryAvailable; }

QDateTime ProjectManager::lastSaved() const { return m_lastSaved; }
QDateTime ProjectManager::lastBackup() const { return m_lastBackup; }
bool ProjectManager::unsavedChanges() const { return m_unsavedChanges; }

void ProjectManager::markProjectClean()
{
    m_savedDoc = m_session->serialize();
    m_lastBackup = {};
    emit lastBackupChanged();
    if (m_unsavedChanges) {
        m_unsavedChanges = false;
        emit unsavedChangesChanged();
    }
    m_changesTimer->start();
}

void ProjectManager::checkUnsavedChanges()
{
    if (!hasProject() || m_loading) return;
    const bool changed = m_session->serialize() != m_savedDoc;
    if (changed == m_unsavedChanges) return;
    m_unsavedChanges = changed;
    emit unsavedChangesChanged();
}

void ProjectManager::markSaved()
{
    m_lastSaved = QDateTime::currentDateTime();
    emit lastSavedChanged();
}

QString ProjectManager::autosavePath() const
{
    return m_projectPath.isEmpty() ? QString() : m_projectPath + QStringLiteral(".autosave");
}

void ProjectManager::setRecoveryAvailable(bool available)
{
    if (m_recoveryAvailable == available) return;
    m_recoveryAvailable = available;
    emit recoveryAvailableChanged();
}

bool ProjectManager::autosaveNow()
{
    if (!hasProject() || m_loading || m_recoveryAvailable) return false;
    const QByteArray doc = m_session->serialize();
    if (doc == m_lastWritten) return false;
    if (!m_session->writeCopy(autosavePath())) {
        qCWarning(lcProject) << "autosave failed:" << autosavePath();
        return false;
    }
    m_lastWritten = doc;
    m_lastBackup = QDateTime::currentDateTime();
    emit lastBackupChanged();
    qCDebug(lcProject) << "autosaved" << autosavePath();
    return true;
}

bool ProjectManager::recoverAutosave()
{
    if (!m_recoveryAvailable) return false;
    setRecoveryAvailable(false);
    m_session->setFilePath(autosavePath());
    const bool ok = m_session->load();
    m_session->setFilePath(m_projectPath);
    if (!ok) {
        emit errorOccurred(tr("Could not recover the autosave."));
        return false;
    }
    m_lastWritten.clear(); // lo recuperado no está en el proyecto: el próximo tick lo guarda
    refreshMissingTracks();
    qCInfo(lcProject) << "recovered autosave for" << m_projectPath;
    return true;
}

void ProjectManager::discardAutosave()
{
    setRecoveryAvailable(false);
    removeAutosave();
}

void ProjectManager::removeAutosave()
{
    const QString path = autosavePath();
    if (!path.isEmpty() && QFileInfo::exists(path)) QFile::remove(path);
}

void ProjectManager::setPresetManager(PresetManager* presets) { m_presets = presets; }

QStringList ProjectManager::missingTracks() const { return m_missingTracks; }

void ProjectManager::refreshMissingTracks()
{
    QStringList missing = m_trackLibrary->missingTracks();
    if (m_presets) {
        const QStringList used = m_presets->allTrackPaths();
        for (const QString& path : used)
            if (!QFileInfo::exists(path) && !missing.contains(path)) missing << path;
    }
    missing.sort();
    if (missing == m_missingTracks) return;
    m_missingTracks = missing;
    if (!m_missingTracks.isEmpty())
        qCWarning(lcProject) << m_missingTracks.size() << "track(s) missing in" << m_projectPath;
    emit missingTracksChanged();
}

bool ProjectManager::relocatePath(const QString& oldPath, const QString& newFile)
{
    // Si la pista solo estaba en algún preset (no en la biblioteca), se
    // importa igualmente.
    const QString newPath = m_trackLibrary->relocateTrack(oldPath, newFile);
    if (newPath.isEmpty()) return false;
    if (m_presets) m_presets->replaceTrackPath(oldPath, newPath);
    return true;
}

bool ProjectManager::relocateTrack(const QString& oldPath, const QUrl& newFile)
{
    if (!newFile.isLocalFile()) {
        emit errorOccurred(tr("Only local files are supported."));
        return false;
    }
    const bool ok = relocatePath(oldPath, newFile.toLocalFile());
    if (!ok) emit errorOccurred(tr("Could not use the file: %1").arg(newFile.toLocalFile()));
    refreshMissingTracks();
    return ok;
}

int ProjectManager::relocateFromFolder(const QUrl& folder)
{
    if (!folder.isLocalFile()) return 0;
    QHash<QString, QString> byName; // nombre de archivo → ruta que falta
    for (const QString& missing : std::as_const(m_missingTracks))
        byName.insert(QFileInfo(missing).fileName(), missing);

    int found = 0;
    QDirIterator it(folder.toLocalFile(), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && !byName.isEmpty()) {
        const QString candidate = it.next();
        const QString name = it.fileName();
        const auto match = byName.constFind(name);
        if (match == byName.constEnd()) continue;
        if (relocatePath(match.value(), candidate)) ++found;
        byName.remove(name);
    }
    refreshMissingTracks();
    qCInfo(lcProject) << "relocated" << found << "track(s) from" << folder.toLocalFile();
    return found;
}

void ProjectManager::dismissMissingTracks()
{
    if (m_missingTracks.isEmpty()) return;
    m_missingTracks.clear();
    emit missingTracksChanged();
}

bool ProjectManager::openProjectFromUrl(const QUrl& url)
{
    if (!url.isLocalFile()) {
        emit errorOccurred(tr("Only local files are supported."));
        return false;
    }
    return openProject(url.toLocalFile());
}

void ProjectManager::closeProject()
{
    if (!hasProject()) return;
    m_autosaveTimer->stop();
    m_changesTimer->stop();
    if (!m_recoveryAvailable && m_session->save()) removeAutosave();
    setRecoveryAvailable(false);
    dismissMissingTracks();
    m_projectPath.clear();
    m_projectDir.clear();
    m_projectName.clear();
    m_settings->setLastProject(QString());
    emit projectChanged();
}

bool ProjectManager::save()
{
    if (!hasProject()) return false;
    // Con un autoguardado pendiente de decidir no se pisa el proyecto: se
    // perdería la opción de recuperarlo.
    if (m_recoveryAvailable) return false;
    if (!m_session->save()) return false;
    m_lastWritten = m_session->serialize();
    removeAutosave();
    markSaved();
    markProjectClean();
    qCInfo(lcProject) << "saved project" << m_projectPath;
    return true;
}

bool ProjectManager::openLastProject()
{
    const QString last = m_settings->lastProject();
    if (last.isEmpty() || !QFileInfo::exists(last)) return false;
    return openProject(last);
}

void ProjectManager::removeRecent(const QString& projectFile)
{
    const QString abs = QFileInfo(projectFile).absoluteFilePath();
    QStringList recent = m_settings->recentProjects();
    if (recent.removeAll(abs) > 0) {
        m_settings->setRecentProjects(recent);
        emit recentProjectsChanged();
    }
}

void ProjectManager::pushRecent(const QString& projectFile)
{
    const QString abs = QFileInfo(projectFile).absoluteFilePath();
    QStringList recent = m_settings->recentProjects();
    recent.removeAll(abs);
    recent.prepend(abs);
    while (recent.size() > k_MaxRecent) recent.removeLast();
    m_settings->setRecentProjects(recent);
    emit recentProjectsChanged();
}

// --- Paquete del proyecto ---

bool ProjectManager::packaging() const { return m_packageThread != nullptr; }
double ProjectManager::packageProgress() const { return m_packageProgress; }

QString ProjectManager::packageProjectName(const QUrl& packageFile) const
{
    return packageFile.isLocalFile() ? ProjectPackage::projectName(packageFile.toLocalFile())
                                     : QString();
}

bool ProjectManager::exportPackage(const QUrl& packageFile)
{
    if (!hasProject() || packaging()) return false;
    if (!packageFile.isLocalFile()) {
        emit errorOccurred(tr("Only local locations are supported."));
        return false;
    }
    // Se empaqueta el proyecto tal como está ahora: primero se guarda. Con un
    // autoguardado pendiente de decidir se empaqueta el archivo del proyecto.
    if (!m_recoveryAvailable && !save()) {
        emit errorOccurred(tr("Could not save the project before packaging it."));
        return false;
    }
    QString target = packageFile.toLocalFile();
    if (QFileInfo(target).suffix().compare(QLatin1String(ProjectPackage::k_Extension),
                                           Qt::CaseInsensitive) != 0)
        target += QLatin1Char('.') + QLatin1String(ProjectPackage::k_Extension);
    const QString project = m_projectPath;
    startPackageJob(
        [this, project, target](QString* path, QString* error) {
            *path = target;
            return ProjectPackage::write(project, target, error, [this](qint64 done, qint64 total) {
                m_packageProgressValue.store(total > 0 ? double(done) / double(total) : 0.0);
                return !m_packageCancel.load();
            });
        },
        true);
    return true;
}

bool ProjectManager::importPackage(const QUrl& packageFile, const QUrl& destinationFolder)
{
    if (packaging()) return false;
    if (!packageFile.isLocalFile() || !destinationFolder.isLocalFile()) {
        emit errorOccurred(tr("Only local locations are supported."));
        return false;
    }
    const QString package = packageFile.toLocalFile();
    const QString dest = destinationFolder.toLocalFile();
    startPackageJob(
        [this, package, dest](QString* path, QString* error) {
            return ProjectPackage::read(
                package, dest, path, error, [this](qint64 done, qint64 total) {
                    m_packageProgressValue.store(total > 0 ? double(done) / double(total) : 0.0);
                    return !m_packageCancel.load();
                });
        },
        false);
    return true;
}

void ProjectManager::cancelPackage() { m_packageCancel.store(true); }

void ProjectManager::waitForPackage()
{
    while (m_packageThread) {
        m_packageThread->wait(50);
        QCoreApplication::sendPostedEvents(this);
        QCoreApplication::processEvents();
    }
}

void ProjectManager::startPackageJob(std::function<bool(QString*, QString*)> job, bool exported)
{
    m_packageCancel.store(false);
    m_packageProgressValue.store(0.0);
    m_packageProgress = 0.0;
    emit packageProgressChanged();

    m_packageThread = QThread::create([this, job = std::move(job), exported]() {
        QString path;
        QString error;
        const bool ok = job(&path, &error);
        QMetaObject::invokeMethod(
            this,
            [this, exported, ok, path, error]() { finishPackageJob(exported, ok, path, error); },
            Qt::QueuedConnection);
    });
    m_packageThread->setObjectName(QStringLiteral("LumaPackage"));
    if (!m_packageTimer) {
        m_packageTimer = new QTimer(this);
        m_packageTimer->setInterval(100);
        connect(m_packageTimer, &QTimer::timeout, this, [this]() {
            const double p = m_packageProgressValue.load();
            if (p != m_packageProgress) {
                m_packageProgress = p;
                emit packageProgressChanged();
            }
        });
    }
    m_packageTimer->start();
    m_packageThread->start();
    emit packagingChanged();
}

void ProjectManager::finishPackageJob(bool exported, bool ok, const QString& path,
                                      const QString& error)
{
    if (m_packageThread) {
        m_packageThread->wait();
        delete m_packageThread;
        m_packageThread = nullptr;
    }
    m_packageTimer->stop();
    m_packageProgress = ok ? 1.0 : 0.0;
    emit packageProgressChanged();
    emit packagingChanged();

    const bool cancelled = m_packageCancel.load();
    bool opened = ok;
    if (ok && !exported) {
        if (hasProject()) closeProject();
        opened = openProject(path);
    }
    if (!ok && !cancelled) emit errorOccurred(error);
    qCInfo(lcProject) << (exported ? "export" : "import") << "package" << (ok ? "done:" : "failed:")
                      << (ok ? path : error);
    emit packageFinished(exported, opened, path, cancelled ? QString() : error);
}
