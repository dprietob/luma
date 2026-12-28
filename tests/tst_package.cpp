// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Paquete del proyecto (fase 8): el proyecto y todas sus pistas en un .lumapkg
// (tar) que se puede abrir en otro equipo.

#include "AppSettings.h"
#include "AudioEngine.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "ProjectManager.h"
#include "ProjectPackage.h"
#include "SessionManager.h"
#include "TrackLibrary.h"

#include "MockAudioBackend.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray readFile(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QJsonObject readJson(const QString& path)
{
    return QJsonDocument::fromJson(readFile(path)).object();
}

QByteArray pattern(int size, char seed)
{
    QByteArray b(size, '\0');
    for (int i = 0; i < size; ++i) b[i] = static_cast<char>(seed + i * 7);
    return b;
}

// Proyecto de prueba: una pista dentro, otra fuera y otra fuera con el mismo
// nombre que la de dentro (la copia no debe pisarla).
struct Fixture
{
    QTemporaryDir root;
    QTemporaryDir external;
    QString projectFile;
    QString externalTrack;
    QString externalSameName;

    Fixture(const QString& name = QStringLiteral("Gira 2026"))
    {
        const QString dir = root.filePath(name);
        projectFile = dir + QLatin1Char('/') + name + QStringLiteral(".luma");
        writeFile(dir + QStringLiteral("/tracklist/Intro.wav"), pattern(3000, 1));
        externalTrack = external.filePath(QStringLiteral("Lluvia ñ.wav"));
        writeFile(externalTrack, pattern(70000, 2));
        externalSameName = external.filePath(QStringLiteral("otra/Intro.wav"));
        writeFile(externalSameName, pattern(1234, 3));
        writeFile(dir + QStringLiteral("/.oculto"), "x");
        writeFile(projectFile + QStringLiteral(".autosave"), "{}");

        QJsonObject channel { { QStringLiteral("filePath"), externalTrack } };
        QJsonObject preset { { QStringLiteral("channels"), QJsonArray { channel } } };
        QJsonObject doc {
            { QStringLiteral("tracks"), QJsonArray { QStringLiteral("tracklist/Intro.wav"),
                                                     externalTrack, externalSameName } },
            { QStringLiteral("trackDurationsMs"), QJsonObject { { externalTrack, 1500 } } },
            { QStringLiteral("presets"), QJsonArray { preset } },
            { QStringLiteral("other"), QStringLiteral("/ruta/que/no/existe.wav") },
        };
        writeFile(projectFile, QJsonDocument(doc).toJson());
    }
};

} // namespace

class TstPackage : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void roundTrip_shouldBringExternalTracksInside();
    void package_shouldBeReadableByTar();
    void import_shouldNotOverwriteExistingFolder();
    void import_shouldRejectUnsafePaths();
    void import_shouldRejectOtherFiles();
    void cancel_shouldLeaveNoFiles();
    void longNames_shouldSurvive();
    void projectManager_exportAndImport();
};

void TstPackage::roundTrip_shouldBringExternalTracksInside()
{
    Fixture fx;
    QTemporaryDir out;
    const QString pkg = out.filePath(QStringLiteral("gira.lumapkg"));
    QString error;
    QVERIFY2(ProjectPackage::write(fx.projectFile, pkg, &error), qPrintable(error));
    QCOMPARE(ProjectPackage::projectName(pkg), QStringLiteral("Gira 2026"));

    QString opened;
    QVERIFY2(ProjectPackage::read(pkg, out.path(), &opened, &error), qPrintable(error));
    const QString dir = out.filePath(QStringLiteral("Gira 2026"));
    QCOMPARE(opened, dir + QStringLiteral("/Gira 2026.luma"));

    // Pistas: la de dentro igual, las de fuera copiadas en tracklist/externas.
    QCOMPARE(readFile(dir + QStringLiteral("/tracklist/Intro.wav")), pattern(3000, 1));
    QCOMPARE(readFile(dir + QStringLiteral("/tracklist/externas/Lluvia ñ.wav")), pattern(70000, 2));
    QCOMPARE(readFile(dir + QStringLiteral("/tracklist/externas/Intro.wav")), pattern(1234, 3));
    // Ni ocultos ni autoguardados.
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/.oculto")));
    QVERIFY(!QFileInfo::exists(opened + QStringLiteral(".autosave")));

    // Rutas reescritas (también como clave) a relativas al proyecto.
    const QJsonObject doc = readJson(opened);
    const QJsonArray tracks = doc.value(QStringLiteral("tracks")).toArray();
    QCOMPARE(tracks.at(0).toString(), QStringLiteral("tracklist/Intro.wav"));
    QCOMPARE(tracks.at(1).toString(), QStringLiteral("tracklist/externas/Lluvia ñ.wav"));
    QCOMPARE(tracks.at(2).toString(), QStringLiteral("tracklist/externas/Intro.wav"));
    QVERIFY(doc.value(QStringLiteral("trackDurationsMs"))
                .toObject()
                .contains(QStringLiteral("tracklist/externas/Lluvia ñ.wav")));
    QCOMPARE(doc.value(QStringLiteral("presets"))
                 .toArray()
                 .at(0)
                 .toObject()
                 .value(QStringLiteral("channels"))
                 .toArray()
                 .at(0)
                 .toObject()
                 .value(QStringLiteral("filePath"))
                 .toString(),
             QStringLiteral("tracklist/externas/Lluvia ñ.wav"));
    // Lo que no es un archivo existente se deja tal cual.
    QCOMPARE(doc.value(QStringLiteral("other")).toString(),
             QStringLiteral("/ruta/que/no/existe.wav"));
    // El original no se toca.
    QCOMPARE(readJson(fx.projectFile).value(QStringLiteral("tracks")).toArray().at(1).toString(),
             fx.externalTrack);
}

void TstPackage::package_shouldBeReadableByTar()
{
    const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tar.isEmpty()) QSKIP("tar not available");
    Fixture fx;
    QTemporaryDir out;
    const QString pkg = out.filePath(QStringLiteral("p.lumapkg"));
    QVERIFY(ProjectPackage::write(fx.projectFile, pkg, nullptr));

    QProcess p;
    p.start(tar, { QStringLiteral("-xf"), pkg, QStringLiteral("-C"), out.path() });
    QVERIFY(p.waitForFinished());
    QCOMPARE(p.exitCode(), 0);
    QCOMPARE(readFile(out.filePath(QStringLiteral("Gira 2026/tracklist/externas/Lluvia ñ.wav"))),
             pattern(70000, 2));
    QVERIFY(QFileInfo::exists(out.filePath(QStringLiteral("luma-package.json"))));
}

void TstPackage::import_shouldNotOverwriteExistingFolder()
{
    Fixture fx;
    QTemporaryDir out;
    const QString pkg = out.filePath(QStringLiteral("p.lumapkg"));
    QVERIFY(ProjectPackage::write(fx.projectFile, pkg, nullptr));
    writeFile(out.filePath(QStringLiteral("Gira 2026/mio.txt")), "no tocar");

    QString opened;
    QVERIFY(ProjectPackage::read(pkg, out.path(), &opened, nullptr));
    QCOMPARE(opened, out.filePath(QStringLiteral("Gira 2026 (2)/Gira 2026.luma")));
    QCOMPARE(readFile(out.filePath(QStringLiteral("Gira 2026/mio.txt"))), QByteArray("no tocar"));
    QVERIFY(ProjectPackage::read(pkg, out.path(), &opened, nullptr));
    QCOMPARE(opened, out.filePath(QStringLiteral("Gira 2026 (3)/Gira 2026.luma")));
}

void TstPackage::import_shouldRejectUnsafePaths()
{
    const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tar.isEmpty()) QSKIP("tar not available");
    // Paquete malicioso hecho con tar: manifiesto válido y una entrada que
    // sale de la carpeta del proyecto.
    QTemporaryDir src;
    QTemporaryDir out;
    writeFile(src.filePath(QStringLiteral("luma-package.json")),
              R"({"format":"luma-package","version":1,"name":"P"})");
    writeFile(src.filePath(QStringLiteral("P/P.luma")), "{}");
    writeFile(src.filePath(QStringLiteral("evil.txt")), "evil");
    const QString pkg = out.filePath(QStringLiteral("bad.lumapkg"));
    QProcess p;
    p.setWorkingDirectory(src.path());
    p.start(tar, { QStringLiteral("--format=ustar"), QStringLiteral("-cf"), pkg,
                   QStringLiteral("luma-package.json"), QStringLiteral("P/P.luma"),
                   QStringLiteral("--transform=s,^evil.txt,P/../../evil.txt,"),
                   QStringLiteral("evil.txt") });
    QVERIFY(p.waitForFinished());
    QCOMPARE(p.exitCode(), 0);

    QTemporaryDir dest;
    QString error;
    QVERIFY(!ProjectPackage::read(pkg, dest.path(), nullptr, &error));
    QVERIFY(error.contains(QStringLiteral("unsafe")));
    QVERIFY(!QFileInfo::exists(QDir(dest.path()).filePath(QStringLiteral("../evil.txt"))));
    QVERIFY(!QFileInfo::exists(QDir(dest.path()).filePath(QStringLiteral("P"))));
}

void TstPackage::import_shouldRejectOtherFiles()
{
    QTemporaryDir out;
    const QString junk = out.filePath(QStringLiteral("x.lumapkg"));
    writeFile(junk, pattern(5000, 9));
    QString error;
    QVERIFY(ProjectPackage::projectName(junk).isEmpty());
    QVERIFY(!ProjectPackage::read(junk, out.path(), nullptr, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(
        !ProjectPackage::read(out.filePath(QStringLiteral("nope")), out.path(), nullptr, &error));
}

void TstPackage::cancel_shouldLeaveNoFiles()
{
    Fixture fx;
    QTemporaryDir out;
    const QString pkg = out.filePath(QStringLiteral("p.lumapkg"));
    QString error;
    QVERIFY(!ProjectPackage::write(fx.projectFile, pkg, &error,
                                   [](qint64 done, qint64) { return done < 10000; }));
    QVERIFY(!QFileInfo::exists(pkg));
    QCOMPARE(QDir(out.path()).entryList(QDir::Files | QDir::Hidden).size(), 0);

    QVERIFY(ProjectPackage::write(fx.projectFile, pkg, nullptr));
    QTemporaryDir dest;
    QVERIFY(!ProjectPackage::read(pkg, dest.path(), nullptr, &error,
                                  [](qint64 done, qint64) { return done < 10000; }));
    QCOMPARE(QDir(dest.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 0);
}

void TstPackage::longNames_shouldSurvive()
{
    const QString name = QString(120, QChar(u'é'));
    Fixture fx(QStringLiteral("Proyecto"));
    const QString longTrack =
        fx.external.filePath(QString(150, QLatin1Char('a')) + QStringLiteral(".wav"));
    writeFile(longTrack, pattern(100, 4));
    QJsonObject doc = readJson(fx.projectFile);
    QJsonArray tracks = doc.value(QStringLiteral("tracks")).toArray();
    tracks.append(longTrack);
    doc[QStringLiteral("tracks")] = tracks;
    writeFile(fx.projectFile, QJsonDocument(doc).toJson());
    writeFile(QFileInfo(fx.projectFile).absolutePath() + QStringLiteral("/tracklist/") + name +
                  QStringLiteral(".wav"),
              pattern(200, 5));

    QTemporaryDir out;
    const QString pkg = out.filePath(QStringLiteral("p.lumapkg"));
    QVERIFY(ProjectPackage::write(fx.projectFile, pkg, nullptr));
    QString opened;
    QVERIFY(ProjectPackage::read(pkg, out.path(), &opened, nullptr));
    const QString dir = QFileInfo(opened).absolutePath();
    QCOMPARE(readFile(dir + QStringLiteral("/tracklist/") + name + QStringLiteral(".wav")),
             pattern(200, 5));
    QCOMPARE(readFile(dir + QStringLiteral("/tracklist/externas/") +
                      QString(150, QLatin1Char('a')) + QStringLiteral(".wav")),
             pattern(100, 4));
}

void TstPackage::projectManager_exportAndImport()
{
    QTemporaryDir dir;
    QTemporaryDir external;
    QTemporaryDir other;
    const QString track = external.filePath(QStringLiteral("fuera.wav"));
    writeFile(track, pattern(4096, 6));

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets);
    AppSettings settings;
    ProjectManager pm(&session, &lib, &settings);
    QVERIFY(pm.createProject(dir.path(), QStringLiteral("Show")));
    QVERIFY(lib.addFile(track));

    QSignalSpy finished(&pm, &ProjectManager::packageFinished);
    QSignalSpy busy(&pm, &ProjectManager::packagingChanged);
    const QString pkg = other.filePath(QStringLiteral("show")); // sin extensión
    QVERIFY(pm.exportPackage(QUrl::fromLocalFile(pkg)));
    QVERIFY(pm.packaging());
    QVERIFY(!pm.exportPackage(QUrl::fromLocalFile(pkg))); // una cada vez
    pm.waitForPackage();
    QVERIFY(!pm.packaging());
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.at(0).at(1).toBool(), true);
    QCOMPARE(finished.at(0).at(2).toString(), pkg + QStringLiteral(".lumapkg"));
    QCOMPARE(pm.packageProjectName(QUrl::fromLocalFile(pkg + QStringLiteral(".lumapkg"))),
             QStringLiteral("Show"));

    QVERIFY(pm.importPackage(QUrl::fromLocalFile(pkg + QStringLiteral(".lumapkg")),
                             QUrl::fromLocalFile(other.path())));
    pm.waitForPackage();
    QCOMPARE(finished.size(), 2);
    QCOMPARE(finished.at(1).at(1).toBool(), true);
    QCOMPARE(pm.projectPath(), other.filePath(QStringLiteral("Show/Show.luma")));
    QCOMPARE(lib.count(), 1);
    QVERIFY(lib.trackPaths().first().startsWith(other.filePath(QStringLiteral("Show/tracklist"))));
    QCOMPARE(readFile(lib.trackPaths().first()), pattern(4096, 6));
}

QTEST_GUILESS_MAIN(TstPackage)
#include "tst_package.moc"
