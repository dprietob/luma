// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Migración de proyectos de Luma 1.0 (fase 10).
//
// tests/fixtures/v1/ tiene proyectos guardados por Luma 1.0.0 de verdad
// (compilado desde la etiqueta 1.0.0): «Teatro 1.0» con 3 presets, efectos,
// región, orden de canales, un flow y una pista fuera del proyecto que ya no
// existe; «Radio 1.0» con un solo preset. Se abren con Luma 2.0 completo, se
// guardan y se vuelven a abrir: nada se pierde y el segundo guardado es igual
// al primero.

#include "AppSettings.h"
#include "AudioChannel.h"
#include "AudioDeviceManager.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "ProjectManager.h"
#include "ProjectPackage.h"
#include "SessionManager.h"
#include "TrackLibrary.h"
#include "TrackTimeline.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"

#include "MockAudioBackend.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

struct Luma
{
    MockAudioBackend backend;
    MasterBus master { &backend };
    TrackLibrary lib;
    AudioEngine engine { &backend, &master, &lib };
    PresetManager presets { &engine, &master };
    FlowManager flows { &engine, &presets, &backend };
    CueList cues { &engine, &presets, &flows };
    AudioDeviceManager devices { &backend };
    SessionManager session { &lib, &presets };
    AppSettings settings;
    ProjectManager pm { &session, &lib, &settings };

    Luma()
    {
        session.setFlowManager(&flows);
        session.setCueList(&cues);
        session.setAudioEngine(&engine);
        session.setAudioDeviceManager(&devices);
        pm.setPresetManager(&presets);
    }
    AudioChannel* ch(int i) { return engine.channelAt(i); }
};

bool copyTree(const QString& from, const QString& to)
{
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString src = it.next();
        const QString dst = QDir(to).filePath(QDir(from).relativeFilePath(src));
        QDir().mkpath(QFileInfo(dst).absolutePath());
        if (!QFile::copy(src, dst)) return false;
    }
    return true;
}

QJsonObject readJson(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object()
                                       : QJsonObject();
}

} // namespace

class TstMigration : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString project(const QString& name)
    {
        const QString to = m_dir.filePath(name);
        if (!QFileInfo::exists(to)) copyTree(QStringLiteral(FIXTURES_DIR "/v1/") + name, to);
        return QDir(to).filePath(name + QStringLiteral(".luma"));
    }

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
    void teatro_shouldOpenWithEverything();
    void teatro_shouldSaveAndReopenUnchanged();
    void radio_singlePreset_shouldOpen();
    void v1Project_shouldPackageAndUnpack();
};

void TstMigration::teatro_shouldOpenWithEverything()
{
    Luma l;
    QSignalSpy errors(&l.session, &SessionManager::errorOccurred);
    QSignalSpy notices(&l.session, &SessionManager::noticeOccurred);
    QVERIFY(l.pm.openProject(project(QStringLiteral("Teatro 1.0"))));
    QCOMPARE(errors.count(), 0);
    // La campana usaba retardo y distorsión, que la 2.0 ya no tiene: se avisa.
    QCOMPARE(notices.count(), 1);
    QVERIFY(notices.at(0).at(0).toString().contains(QStringLiteral("P1 Campana")));

    // Preset 1: nombres, volúmenes, panorama, bucle, AUX → salida AUX.
    QCOMPARE(l.presets.activePreset(), 0);
    QCOMPARE(l.engine.channelCount(), 12);
    QCOMPARE(l.ch(0)->name(), QStringLiteral("Obertura"));
    QVERIFY(qAbs(l.ch(0)->volume() - 0.7f) < 1e-4f);
    QCOMPARE(l.ch(0)->color(), QColor(QStringLiteral("#ff6b2c")));
    QCOMPARE(l.ch(0)->fadeSeconds(), 4);
    QCOMPARE(l.ch(0)->fadeMode(), 2);
    QVERIFY(l.ch(0)->effects()->eqEnabled());
    QVERIFY(qAbs(l.ch(0)->effects()->eqBands().at(2).toDouble() - 4.5) < 1e-3);
    QVERIFY(qAbs(l.ch(0)->timeline()->start() - 0.1) < 1e-4);
    QVERIFY(qAbs(l.ch(0)->timeline()->end() - 0.9) < 1e-4);
    QCOMPARE(l.ch(1)->name(), QStringLiteral("Lluvia"));
    QVERIFY(l.ch(1)->loop());
    QCOMPARE(l.ch(1)->output(), 1);
    QVERIFY(qAbs(l.ch(1)->pan() + 0.4f) < 1e-4f);
    QVERIFY(l.ch(1)->effects()->reverbEnabled());
    QVERIFY(qAbs(l.ch(2)->fadeMin() - 0.1f) < 1e-4f);
    QVERIFY(qAbs(l.ch(2)->fadeMax() - 0.9f) < 1e-4f);
    QVERIFY(l.ch(4)->effects()->pitchEnabled());
    QVERIFY(qAbs(l.ch(4)->effects()->pitchSemitones() + 3.0f) < 1e-4f);
    QVERIFY(l.ch(4)->effects()->speedEnabled());
    QVERIFY(qAbs(l.master.channelMasterVolume() - 0.75f) < 1e-4f);

    // La pista que estaba fuera del proyecto (en otro equipo) se avisa.
    QCOMPARE(l.pm.missingTracks().size(), 1);
    QVERIFY(l.pm.missingTracks().first().endsWith(QStringLiteral("externo.wav")));

    // Orden de canales, cuadrícula, flow, y sin cues todavía.
    QCOMPARE(l.engine.channelOrder().first().toInt(), 4);
    QVERIFY(l.engine.gridMode());
    QCOMPARE(l.flows.flows().size(), 1);
    QCOMPARE(l.cues.count(), 0);

    // Los proyectos de la 1.0 conservan su ley de panorama (balance).
    QCOMPARE(l.engine.panLaw(), int(IAudioBackend::PanBalance));

    // Preset 2: otras pistas, otro master.
    l.presets.selectPreset(1);
    QCOMPARE(l.ch(0)->name(), QStringLiteral("Piano"));
    QVERIFY(qAbs(l.ch(0)->volume() - 0.5f) < 1e-4f);
    QCOMPARE(l.ch(3)->name(), QStringLiteral("Voz"));
    QVERIFY(l.ch(0)->filePath().endsWith(QStringLiteral("piano.wav")));
    QVERIFY(qAbs(l.master.channelMasterVolume() - 0.9f) < 1e-4f);
}

void TstMigration::teatro_shouldSaveAndReopenUnchanged()
{
    // Copia propia (este test guarda).
    const QString dir = m_dir.filePath(QStringLiteral("save"));
    QVERIFY(copyTree(QStringLiteral(FIXTURES_DIR "/v1/Teatro 1.0"), dir));
    const QString path = QDir(dir).filePath(QStringLiteral("Teatro 1.0.luma"));
    const QJsonObject original = readJson(path);
    QVERIFY(!original.contains(QStringLiteral("schemaVersion")));

    {
        Luma l;
        QVERIFY(l.pm.openProject(path));
        QVERIFY(l.pm.save());
    }
    const QJsonObject first = readJson(path);
    QCOMPARE(first.value(QStringLiteral("schemaVersion")).toInt(), SessionManager::k_SchemaVersion);
    QCOMPARE(first.value(QStringLiteral("panLaw")).toInt(), 1);
    // Rutas: siguen relativas al proyecto; la de fuera, absoluta.
    const QJsonArray presets = first.value(QStringLiteral("presets")).toArray();
    const QJsonArray channels =
        presets.at(0).toObject().value(QStringLiteral("channels")).toArray();
    QStringList files;
    for (const QJsonValue& c : channels)
        files << c.toObject().value(QStringLiteral("filePath")).toString();
    QVERIFY(files.contains(QStringLiteral("tracklist/obertura.wav")));
    QVERIFY(files.contains(QStringLiteral("/media/otro-equipo/sonido/externo.wav")));
    // El AUX de la 1.0 queda como salida 1 (y aux para quien lo lea con la 1.0).
    bool sawAux = false;
    for (const QJsonValue& c : channels) {
        const QJsonObject o = c.toObject();
        if (o.value(QStringLiteral("name")).toString() == QLatin1String("Lluvia")) {
            QCOMPARE(o.value(QStringLiteral("output")).toInt(), 1);
            QVERIFY(o.value(QStringLiteral("aux")).toBool());
            sawAux = true;
        }
    }
    QVERIFY(sawAux);

    {
        Luma l;
        QVERIFY(l.pm.openProject(path));
        QCOMPARE(l.ch(0)->name(), QStringLiteral("Obertura"));
        QCOMPARE(l.engine.panLaw(), 1);
        QVERIFY(l.pm.save());
    }
    QCOMPARE(readJson(path), first); // abrir y guardar otra vez no cambia nada
}

void TstMigration::radio_singlePreset_shouldOpen()
{
    Luma l;
    QSignalSpy notices(&l.session, &SessionManager::noticeOccurred);
    QVERIFY(l.pm.openProject(project(QStringLiteral("Radio 1.0"))));
    QCOMPARE(notices.count(), 0);
    QCOMPARE(l.engine.channelCount(), 8);
    QCOMPARE(l.ch(0)->name(), QStringLiteral("Locutor"));
    QCOMPARE(l.ch(7)->name(), QStringLiteral("Sintonía"));
    QVERIFY(qAbs(l.ch(7)->volume() - 0.6f) < 1e-4f);
    QVERIFY(l.pm.missingTracks().isEmpty());
    QCOMPARE(l.lib.count(), 2);
    QCOMPARE(l.devices.outputNames().at(0), QStringLiteral("MAIN"));
}

void TstMigration::v1Project_shouldPackageAndUnpack()
{
    // Un proyecto de la 1.0 también se puede llevar a otro equipo en paquete.
    const QString dir = m_dir.filePath(QStringLiteral("pkg"));
    QVERIFY(
        copyTree(QStringLiteral(FIXTURES_DIR "/v1/Radio 1.0"), dir + QStringLiteral("/Radio 1.0")));
    const QString pkg = dir + QStringLiteral("/radio.lumapkg");
    QString error;
    QVERIFY2(ProjectPackage::write(dir + QStringLiteral("/Radio 1.0/Radio 1.0.luma"), pkg, &error),
             qPrintable(error));
    QTemporaryDir out;
    QString opened;
    QVERIFY(ProjectPackage::read(pkg, out.path(), &opened, &error));
    Luma l;
    QVERIFY(l.pm.openProject(opened));
    QCOMPARE(l.ch(0)->name(), QStringLiteral("Locutor"));
    QVERIFY(l.pm.missingTracks().isEmpty());
}

QTEST_GUILESS_MAIN(TstMigration)
#include "tst_migration.moc"
