// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AppSettings.h"
#include "AudioChannel.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "ProjectManager.h"
#include "SessionManager.h"
#include "TrackLibrary.h"

#include "MockAudioBackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TstProject : public QObject
{
    Q_OBJECT

private:
    QString makeWav(const QString& path)
    {
        QFile f(path);
        [[maybe_unused]] const bool ok = f.open(QIODevice::WriteOnly);
        Q_ASSERT(ok);
        f.write("RIFF");
        f.close();
        return path;
    }

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void should_createProjectDirsAndFile();
    void should_copyTrackIntoTracklistWithRelativePath();
    void should_reopenProjectAfterOriginalDeleted();
    void should_listRecentProjects();
    void should_keepMissingTracks_withSavedDuration();
    void should_detectAndRelocateMissingTracks_fromFolder();
    void autosave_shouldWriteOnlyWhenChanged_andBeRemovedOnSave();
    void autosave_shouldOfferRecovery_afterUnexpectedExit();
};

void TstProject::should_createProjectDirsAndFile()
{
    QTemporaryDir dir;
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);

    QVERIFY(pm.createProject(dir.path(), QStringLiteral("MyProj")));
    QVERIFY(pm.hasProject());
    QCOMPARE(pm.projectName(), QStringLiteral("MyProj"));

    const QString projDir = QDir(dir.path()).filePath(QStringLiteral("MyProj"));
    QVERIFY(QFileInfo::exists(QDir(projDir).filePath(QStringLiteral("MyProj.luma"))));
    QVERIFY(QFileInfo(QDir(projDir).filePath(QStringLiteral("tracklist"))).isDir());
}

void TstProject::should_copyTrackIntoTracklistWithRelativePath()
{
    QTemporaryDir dir;
    QTemporaryDir external;
    const QString src = makeWav(external.filePath(QStringLiteral("song.wav")));

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);

    QVERIFY(pm.createProject(dir.path(), QStringLiteral("Proj")));
    const QString projDir = QDir(dir.path()).filePath(QStringLiteral("Proj"));
    const QString trackDir = QDir(projDir).filePath(QStringLiteral("tracklist"));

    QVERIFY(lib.addFile(src));
    QCOMPARE(lib.count(), 1);
    const QString stored = lib.trackPaths().first();
    QVERIFY(stored.startsWith(trackDir));
    QVERIFY(QFileInfo::exists(stored));

    QVERIFY(pm.save());

    QFile projFile(QDir(projDir).filePath(QStringLiteral("Proj.luma")));
    QVERIFY(projFile.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(projFile.readAll()).object();
    projFile.close();
    const QJsonArray tracks = root.value(QStringLiteral("tracks")).toArray();
    QCOMPARE(tracks.size(), 1);
    QCOMPARE(tracks.at(0).toString(), QStringLiteral("tracklist/song.wav"));
}

void TstProject::should_reopenProjectAfterOriginalDeleted()
{
    QTemporaryDir dir;
    QTemporaryDir external;
    const QString src = makeWav(external.filePath(QStringLiteral("loop.wav")));
    const QString projDir = QDir(dir.path()).filePath(QStringLiteral("P"));
    const QString projectFile = QDir(projDir).filePath(QStringLiteral("P.luma"));

    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets);
        AppSettings settings;
        ProjectManager pm(&session, &lib, &settings);

        QVERIFY(pm.createProject(dir.path(), QStringLiteral("P")));
        QVERIFY(lib.addFile(src));
        QVERIFY(pm.save());
    }

    QVERIFY(QFile::remove(src));

    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets);
        AppSettings settings;
        ProjectManager pm(&session, &lib, &settings);

        QVERIFY(pm.openProject(projectFile));
        QCOMPARE(lib.count(), 1);
        const QString restored = lib.trackPaths().first();
        QVERIFY(restored.startsWith(QDir(projDir).filePath(QStringLiteral("tracklist"))));
        QVERIFY(QFileInfo::exists(restored));
    }
}

void TstProject::should_listRecentProjects()
{
    QTemporaryDir dir;
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);

    QVERIFY(pm.createProject(dir.path(), QStringLiteral("Recent1")));
    const QVariantList recent = pm.recentProjects();
    QVERIFY(!recent.isEmpty());
    QCOMPARE(recent.first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Recent1"));
}

void TstProject::should_keepMissingTracks_withSavedDuration()
{
    TrackLibrary lib;
    const QString gone = QStringLiteral("/no/such/dir/ambient.wav");
    QVERIFY(lib.restoreTrack(gone, 123456));
    QCOMPARE(lib.count(), 1);
    QCOMPARE(lib.durationOf(gone), 123456);
    QCOMPARE(lib.missingTracks(), QStringList { gone });
    QVERIFY(lib.data(lib.index(0), TrackLibrary::MissingRole).toBool());
    QCOMPARE(lib.trackDurations().value(gone), 123456);
}

void TstProject::should_detectAndRelocateMissingTracks_fromFolder()
{
    QTemporaryDir dir;
    QTemporaryDir external;
    const QString src = makeWav(external.filePath(QStringLiteral("rain.wav")));
    const QString projDir = QDir(dir.path()).filePath(QStringLiteral("R"));
    const QString projectFile = QDir(projDir).filePath(QStringLiteral("R.luma"));
    QString copied;

    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets);
        AppSettings settings;
        ProjectManager pm(&session, &lib, &settings);
        pm.setPresetManager(&presets);

        QVERIFY(pm.createProject(dir.path(), QStringLiteral("R")));
        QVERIFY(lib.addFile(src));
        copied = lib.trackPaths().first();
        QVERIFY(engine.bindTrack(0, copied));
        QVERIFY(pm.save());
    }

    // La duración conocida se guarda para no tener que sondear al abrir.
    {
        QFile f(projectFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(f.readAll())
                    .object()
                    .contains(QStringLiteral("trackDurationsMs")));
    }

    // Se pierde la copia del proyecto; aparece una con el mismo nombre en otra carpeta.
    QVERIFY(QFile::remove(copied));
    QTemporaryDir found;
    QVERIFY(QDir(found.path()).mkpath(QStringLiteral("sub")));
    makeWav(QDir(found.path()).filePath(QStringLiteral("sub/rain.wav")));

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);
    pm.setPresetManager(&presets);

    QVERIFY(pm.openProject(projectFile));
    QCOMPARE(lib.count(), 1);
    QCOMPARE(pm.missingTracks(), QStringList { copied });
    QCOMPARE(engine.channelAt(0)->filePath(), copied);
    QCOMPARE(engine.channelAt(0)->loadState(), int(AudioChannel::LoadError));

    QSignalSpy spy(&pm, &ProjectManager::missingTracksChanged);
    QCOMPARE(pm.relocateFromFolder(QUrl::fromLocalFile(found.path())), 1);
    QVERIFY(pm.missingTracks().isEmpty());
    QCOMPARE(spy.count(), 1);
    QVERIFY(lib.missingTracks().isEmpty());

    // La pista vuelve a copiarse dentro del proyecto y el canal la recarga.
    const QString relocated = engine.channelAt(0)->filePath();
    QVERIFY(relocated.startsWith(QDir(projDir).filePath(QStringLiteral("tracklist"))));
    QVERIFY(QFileInfo::exists(relocated));
    QTRY_VERIFY(engine.channelAt(0)->isReady());
}

void TstProject::autosave_shouldWriteOnlyWhenChanged_andBeRemovedOnSave()
{
    QTemporaryDir dir;
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);
    pm.setPresetManager(&presets);

    QVERIFY(pm.createProject(dir.path(), QStringLiteral("A")));
    const QString autosave = pm.autosavePath();
    QVERIFY(autosave.endsWith(QStringLiteral("A.luma.autosave")));

    QVERIFY(!pm.autosaveNow()); // sin cambios: no escribe
    QVERIFY(!QFileInfo::exists(autosave));

    QVERIFY(!pm.unsavedChanges());
    engine.channelAt(0)->setName(QStringLiteral("Cambiado"));
    QTRY_VERIFY(pm.unsavedChanges());
    QVERIFY(pm.autosaveNow());
    QVERIFY(QFileInfo::exists(autosave));
    QVERIFY(pm.lastBackup().isValid());
    QVERIFY(!pm.autosaveNow());   // ya está escrito
    QVERIFY(pm.unsavedChanges()); // la copia de seguridad no guarda el proyecto

    QVERIFY(pm.save());
    QVERIFY(!pm.unsavedChanges());
    QVERIFY(!QFileInfo::exists(autosave)); // al guardar se borra
    QVERIFY(!pm.recoveryAvailable());
}

void TstProject::autosave_shouldOfferRecovery_afterUnexpectedExit()
{
    QTemporaryDir dir;
    QString projectFile;
    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets);
        AppSettings settings;
        ProjectManager pm(&session, &lib, &settings);
        QVERIFY(pm.createProject(dir.path(), QStringLiteral("B")));
        projectFile = pm.projectPath();
        QTest::qWait(1100); // el autoguardado debe ser más nuevo que el proyecto
        engine.channelAt(0)->setName(QStringLiteral("Sin guardar"));
        QVERIFY(pm.autosaveNow());
        // Cierre inesperado: no se llama a closeProject() ni a save().
    }

    for (const bool recover : { true, false }) {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets);
        AppSettings settings;
        ProjectManager pm(&session, &lib, &settings);
        QVERIFY(pm.openProject(projectFile));
        QVERIFY(pm.recoveryAvailable());
        QVERIFY(engine.channelAt(0)->name() != QStringLiteral("Sin guardar"));
        QVERIFY(!pm.save()); // no se pisa el proyecto mientras se decide

        if (recover) {
            QVERIFY(pm.recoverAutosave());
            QCOMPARE(engine.channelAt(0)->name(), QStringLiteral("Sin guardar"));
            QVERIFY(!pm.recoveryAvailable());
            // El autoguardado se conserva hasta guardar: un nuevo cierre
            // inesperado vuelve a ofrecerlo (por eso la siguiente vuelta lo ve).
            QVERIFY(QFileInfo::exists(pm.autosavePath()));
        } else {
            pm.discardAutosave();
            QVERIFY(!QFileInfo::exists(pm.autosavePath()));
            QVERIFY(engine.channelAt(0)->name() != QStringLiteral("Sin guardar"));
            QVERIFY(pm.save());
        }
    }
}

QTEST_MAIN(TstProject)
#include "tst_project.moc"
