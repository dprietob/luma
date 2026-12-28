// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "SessionManager.h"
#include "TrackLibrary.h"

#include "MockAudioBackend.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TstSession : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString makeAudioFile(const QString& name)
    {
        const QString path = m_dir.filePath(name);
        QFile f(path);
        [[maybe_unused]] const bool ok = f.open(QIODevice::WriteOnly);
        Q_ASSERT(ok);
        f.close();
        return path;
    }

private slots:
    void should_roundTripFullSessionState();
    void should_persistIndividuallyAddedTracks();
    void should_returnFalse_when_noSessionFile();
    void should_emitError_when_sessionCorrupt();
    void should_writeExpectedTopLevelKeys();
    void should_writeSchemaVersion();
    void should_loadLegacyProject_withoutSchemaVersion();
    void should_refuseProject_fromNewerSchema();
    void legacyProject_shouldOpen_saveAsSchema2_andReopenWithoutLoss();
    void schema2Additions_shouldRoundTrip();
};

namespace {

// Grafo completo con cues y flows, apuntando a un proyecto en `dir`.
struct Graph
{
    MockAudioBackend backend;
    MasterBus master { &backend };
    TrackLibrary lib;
    AudioEngine engine { &backend, &master, &lib };
    PresetManager presets { &engine, &master };
    FlowManager flows { &engine, &presets, &backend };
    CueList cues { &engine, &presets, &flows };
    SessionManager session;

    Graph(const QString& projectFile, const QString& projectDir)
        : session(&lib, &presets, projectFile)
    {
        session.setProjectDir(projectDir);
        session.setFlowManager(&flows);
        session.setCueList(&cues);
        session.setAudioEngine(&engine);
    }
};

QJsonObject readJson(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

// ¿Está todo `sub` dentro de `full`? (los números se comparan con tolerancia)
bool containsJson(const QJsonValue& full, const QJsonValue& sub, QString* where, const QString& at)
{
    if (sub.isObject()) {
        const QJsonObject s = sub.toObject();
        const QJsonObject f = full.toObject();
        for (auto it = s.constBegin(); it != s.constEnd(); ++it)
            if (!containsJson(f.value(it.key()), it.value(), where,
                              at + QLatin1Char('.') + it.key()))
                return false;
        return true;
    }
    if (sub.isArray()) {
        const QJsonArray s = sub.toArray();
        const QJsonArray f = full.toArray();
        if (f.size() < s.size()) {
            *where = at + QStringLiteral(" (array size)");
            return false;
        }
        for (qsizetype i = 0; i < s.size(); ++i) {
            // Los objetos con "id" (canales, nodos) se buscan por id, no por posición.
            QJsonValue match = f.at(i);
            const QJsonObject so = s.at(i).toObject();
            if (so.contains(QStringLiteral("id")))
                for (const QJsonValue& candidate : f)
                    if (candidate.toObject().value(QStringLiteral("id")) ==
                        so.value(QStringLiteral("id")))
                        match = candidate;
            if (!containsJson(match, s.at(i), where, at + QStringLiteral("[%1]").arg(i)))
                return false;
        }
        return true;
    }
    if (sub.isDouble()) {
        if (full.isDouble() && qAbs(full.toDouble() - sub.toDouble()) < 1e-4) return true;
    } else if (full == sub) {
        return true;
    }
    *where = at;
    return false;
}

} // namespace

void TstSession::should_roundTripFullSessionState()
{
    const QString sessionPath = m_dir.filePath(QStringLiteral("roundtrip.json"));
    const QString wav = makeAudioFile(QStringLiteral("track.wav"));
    const QString libDir = m_dir.path();

    // --- Grafo de origen: fija estado y guarda ---
    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets, sessionPath);

        master.setChannelMasterVolume(0.42f);

        engine.channelAt(0)->setName(QStringLiteral("Bajo"));
        QVERIFY(engine.bindTrack(0, wav));
        engine.setVolume(0, 0.6f);
        engine.setPan(0, -0.3f);
        engine.channelAt(0)->setColor(QColor(QStringLiteral("#3399ff")));
        engine.channelAt(0)->setFadeSeconds(5);
        engine.channelAt(0)->setFadeMode(4);
        engine.channelAt(0)->setLoop(true);

        lib.scanDirectory(libDir);

        QVERIFY(session.save());
        QVERIFY(QFile::exists(sessionPath));
    }

    // --- Grafo destino: carga y verifica ---
    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets, sessionPath);

        QVERIFY(session.load());

        QVERIFY(qAbs(master.channelMasterVolume() - 0.42f) < 1e-4f);

        const AudioChannel* ch = engine.channelAt(0);
        QCOMPARE(ch->name(), QStringLiteral("Bajo"));
        QVERIFY(ch->hasTrack());
        QCOMPARE(ch->filePath(), wav);
        QVERIFY(qAbs(ch->volume() - 0.6f) < 1e-4f);
        QVERIFY(qAbs(ch->pan() - (-0.3f)) < 1e-4f);
        QCOMPARE(presets.bindingsFor(wav), QStringLiteral("P1·C1"));
        QCOMPARE(ch->color(), QColor(QStringLiteral("#3399ff")));
        QCOMPARE(ch->fadeSeconds(), 5);
        QCOMPARE(ch->fadeMode(), 4);
        QVERIFY(ch->loop());

        QVERIFY(lib.libraryPaths().contains(libDir));
    }
}

void TstSession::should_persistIndividuallyAddedTracks()
{
    const QString sessionPath = m_dir.filePath(QStringLiteral("tracks.json"));
    const QString solo = makeAudioFile(QStringLiteral("solo.wav"));

    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets, sessionPath);

        QVERIFY(lib.addFile(solo));
        QCOMPARE(lib.count(), 1);
        QVERIFY(session.save());
    }

    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets, sessionPath);

        QVERIFY(session.load());
        QCOMPARE(lib.count(), 1);
        QCOMPARE(lib.trackPaths().first(), solo);
    }
}

void TstSession::should_returnFalse_when_noSessionFile()
{
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    const QString missing = m_dir.filePath(QStringLiteral("does-not-exist.json"));
    SessionManager session(&lib, &presets, missing);

    QSignalSpy spy(&session, &SessionManager::errorOccurred);
    QCOMPARE(session.load(), false);
    QCOMPARE(spy.count(), 0);
}

void TstSession::should_emitError_when_sessionCorrupt()
{
    const QString path = m_dir.filePath(QStringLiteral("corrupt.json"));
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ esto no es json valido ");
        f.close();
    }

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets, path);

    QSignalSpy spy(&session, &SessionManager::errorOccurred);
    QCOMPARE(session.load(), false);
    QCOMPARE(spy.count(), 1);
}

void TstSession::should_writeExpectedTopLevelKeys()
{
    const QString path = m_dir.filePath(QStringLiteral("keys.json"));
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets, path);

    QVERIFY(session.save());

    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();

    QVERIFY(root.contains(QStringLiteral("trackLibraryPaths")));
    QVERIFY(root.contains(QStringLiteral("activePreset")));
    QVERIFY(root.contains(QStringLiteral("presets")));
    const QJsonArray presetArray = root[QStringLiteral("presets")].toArray();
    QCOMPARE(presetArray.size(), PresetManager::k_PresetCount);

    const QJsonObject scene0 = presetArray.at(0).toObject();
    QVERIFY(scene0.contains(QStringLiteral("channelMasterVolume")));
    QCOMPARE(scene0[QStringLiteral("channels")].toArray().size(),
             AudioEngine::k_DefaultChannelCount);
}

void TstSession::should_writeSchemaVersion()
{
    const QString path = m_dir.filePath(QStringLiteral("schema.json"));
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets, path);
    QVERIFY(session.save());

    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("schemaVersion")).toInt(), SessionManager::k_SchemaVersion);
}

void TstSession::should_loadLegacyProject_withoutSchemaVersion()
{
    // Un proyecto de Luma 1.0 no tiene "schemaVersion": debe abrirse igual.
    const QString path = m_dir.filePath(QStringLiteral("legacy.json"));
    {
        MockAudioBackend backend;
        MasterBus master(&backend);
        TrackLibrary lib;
        AudioEngine engine(&backend, &master, &lib);
        PresetManager presets(&engine, &master);
        SessionManager session(&lib, &presets, path);
        engine.channelAt(2)->setName(QStringLiteral("Legado"));
        QVERIFY(session.save());
    }
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        root.remove(QStringLiteral("schemaVersion"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(root).toJson());
    }

    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets, path);
    QSignalSpy spy(&session, &SessionManager::errorOccurred);
    QVERIFY(session.load());
    QCOMPARE(spy.count(), 0);
    QCOMPARE(engine.channelAt(2)->name(), QStringLiteral("Legado"));
}

void TstSession::should_refuseProject_fromNewerSchema()
{
    QJsonObject root;
    root[QStringLiteral("schemaVersion")] = SessionManager::k_SchemaVersion + 1;
    QString error;
    QVERIFY(!SessionManager::migrateToCurrent(root, &error));
    QVERIFY(!error.isEmpty());

    const QString path = m_dir.filePath(QStringLiteral("future.json"));
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(root).toJson());
    }
    MockAudioBackend backend;
    MasterBus master(&backend);
    TrackLibrary lib;
    AudioEngine engine(&backend, &master, &lib);
    PresetManager presets(&engine, &master);
    SessionManager session(&lib, &presets, path);
    QSignalSpy spy(&session, &SessionManager::errorOccurred);
    QCOMPARE(session.load(), false);
    QCOMPARE(spy.count(), 1);
}

void TstSession::legacyProject_shouldOpen_saveAsSchema2_andReopenWithoutLoss()
{
    // Proyecto con la estructura de Luma 1.0 (como tools/make-reference-project.py):
    // rutas relativas, presets con efectos parciales, presets vacíos y flows.
    QTemporaryDir dir;
    const QString projectDir = dir.filePath(QStringLiteral("Ref"));
    QVERIFY(QDir().mkpath(projectDir + QStringLiteral("/tracklist")));
    const QString projectFile = projectDir + QStringLiteral("/Ref.luma");
    for (const char* name : { "obertura.wav", "lluvia.wav", "trueno.wav" }) {
        QFile f(projectDir + QStringLiteral("/tracklist/") + QLatin1String(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    const QByteArray legacy = R"({
        "schemaVersion": 1,
        "trackLibraryPaths": [],
        "tracks": ["tracklist/obertura.wav", "tracklist/lluvia.wav", "tracklist/trueno.wav"],
        "activePreset": 0,
        "channelCount": 12,
        "presets": [
            { "channelMasterVolume": 0.85, "channels": [
                { "id": 0, "name": "Obertura", "volume": 0.8, "pan": 0.0, "color": "#ff6b2c",
                  "fadeSeconds": 2, "fadeMode": 0, "fadeMax": 1.0, "fadeMin": 0.0,
                  "loop": false, "aux": false, "filePath": "tracklist/obertura.wav" },
                { "id": 1, "name": "Lluvia", "volume": 0.6, "pan": -0.3, "color": "#60a5fa",
                  "fadeSeconds": 3, "fadeMode": 2, "fadeMax": 0.9, "fadeMin": 0.1,
                  "loop": true, "aux": true, "filePath": "tracklist/lluvia.wav" },
                { "id": 4, "name": "Trueno", "volume": 0.9, "pan": 0.0, "color": "#f472b6",
                  "fadeSeconds": 2, "fadeMode": 0, "fadeMax": 1.0, "fadeMin": 0.0,
                  "loop": false, "aux": false, "filePath": "tracklist/trueno.wav",
                  "effects": { "reverbEnabled": true, "reverbRoomSize": 0.8, "reverbMix": 0.35 } }
            ] },
            { "channelMasterVolume": 0.7, "channels": [
                { "id": 0, "name": "Piano", "volume": 0.5, "pan": 0.2, "color": "#fbbf24",
                  "fadeSeconds": 4, "fadeMode": 1, "fadeMax": 1.0, "fadeMin": 0.0,
                  "loop": false, "aux": false, "filePath": "tracklist/lluvia.wav",
                  "effects": { "delayEnabled": true, "delayTime": 350, "delayMix": 0.25 } }
            ] },
            {}, {}, {}, {}, {}, {}, {}, {}
        ],
        "channelOrder": [3, 0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11],
        "gridMode": true,
        "flows": [
            { "id": "f1", "name": "Apertura", "preset": 0,
              "nodes": [ { "id": "n1", "channelId": 0, "x": 260, "y": 120,
                           "config": { "pan": 0.0, "initialVolume": 0.8, "fadeSeconds": 3 } },
                         { "id": "n2", "channelId": 1, "x": 520, "y": 120, "config": {} } ],
              "edges": [ { "from": "start", "to": "n1", "trigger": { "type": "immediate", "seconds": 0 },
                           "originAction": "none", "targetAction": "play" },
                         { "from": "n1", "to": "n2", "trigger": { "type": "elapsed", "seconds": 5 },
                           "originAction": "fadeOut", "targetAction": "fadeIn" } ] }
        ]
    })";
    {
        QFile f(projectFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(legacy);
    }
    const QJsonObject original = QJsonDocument::fromJson(legacy).object();

    // Se abre y se guarda: queda en el esquema 2.
    {
        Graph g(projectFile, projectDir);
        QSignalSpy errors(&g.session, &SessionManager::errorOccurred);
        QVERIFY(g.session.load());
        QCOMPARE(errors.count(), 0);
        QCOMPARE(g.engine.channelAt(1)->name(), QStringLiteral("Lluvia"));
        QVERIFY(g.engine.channelAt(4)->effects()->property("reverbEnabled").toBool());
        QVERIFY(g.session.save());
    }
    const QJsonObject saved = readJson(projectFile);
    QCOMPARE(saved.value(QStringLiteral("schemaVersion")).toInt(), 2);

    // Nada de lo que tenía el proyecto 1.0 se ha perdido ni cambiado.
    QJsonObject expected = original;
    expected.remove(QStringLiteral("schemaVersion"));
    // La biblioteca ordena las pistas por nombre (igual que en 1.0): se
    // comparan como conjunto.
    const auto trackSet = [](const QJsonObject& root) {
        QStringList list;
        for (const QJsonValue& v : root.value(QStringLiteral("tracks")).toArray())
            list << v.toString();
        list.sort();
        return list;
    };
    QCOMPARE(trackSet(saved), trackSet(original));
    expected.remove(QStringLiteral("tracks"));
    QString where;
    QVERIFY2(containsJson(saved, expected, &where, QStringLiteral("root")), qPrintable(where));

    // Se vuelve a abrir y a guardar: el documento no cambia.
    {
        Graph g(projectFile, projectDir);
        QVERIFY(g.session.load());
        QCOMPARE(g.presets.activePreset(), 0);
        QCOMPARE(g.engine.channelOrder().first().toInt(), 3);
        QVERIFY(g.engine.gridMode());
        QCOMPARE(g.flows.flows().size(), 1);
        QVERIFY(g.session.save());
    }
    const QJsonObject resaved = readJson(projectFile);
    QVERIFY2(containsJson(resaved, saved, &where, QStringLiteral("root")), qPrintable(where));
    QVERIFY2(containsJson(saved, resaved, &where, QStringLiteral("root")), qPrintable(where));
}

void TstSession::schema2Additions_shouldRoundTrip()
{
    QTemporaryDir dir;
    const QString projectDir = dir.filePath(QStringLiteral("P"));
    QVERIFY(QDir().mkpath(projectDir + QStringLiteral("/tracklist")));
    const QString projectFile = projectDir + QStringLiteral("/P.luma");
    const QString track = projectDir + QStringLiteral("/tracklist/a.wav");
    {
        QFile f(track);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }

    {
        Graph g(projectFile, projectDir);
        QVERIFY(g.lib.restoreTrack(track, 60000));
        QVERIFY(g.engine.bindTrack(0, track));
        g.engine.channelAt(0)->setVolumeDb(4.5f); // por encima de 0 dB: solo en el esquema 2
        g.engine.channelAt(0)->setMuted(true);
        g.engine.channelAt(1)->setSolo(true);
        g.lib.setLoudness(track, -21.37);
        g.lib.setNormalize(track, true);
        g.engine.setLoudnessTarget(-23.0);
        g.presets.setPresetName(0, QStringLiteral("Prólogo"));
        g.presets.setPresetColor(0, QColor(QStringLiteral("#123456")));
        g.cues.addCue({ { QStringLiteral("name"), QStringLiteral("Uno") },
                        { QStringLiteral("action"), CueList::ActionFadeIn },
                        { QStringLiteral("targetDb"), -6.0 } });
        QVERIFY(g.presets.presetDirty(0));
        QVERIFY(g.session.save());
        QVERIFY(!g.presets.presetDirty(0)); // guardado: sin cambios pendientes
    }

    const QJsonObject saved = readJson(projectFile);
    QCOMPARE(saved.value(QStringLiteral("normalizedTracks")).toArray().first().toString(),
             QStringLiteral("tracklist/a.wav")); // rutas relativas al proyecto

    Graph g(projectFile, projectDir);
    QVERIFY(g.session.load());
    QVERIFY(qAbs(g.engine.channelAt(0)->volumeDb() - 4.5f) < 1e-3f);
    QVERIFY(g.engine.channelAt(0)->muted());
    QVERIFY(g.engine.channelAt(1)->solo());
    QVERIFY(!g.engine.channelAt(0)->audible());
    QCOMPARE(g.lib.loudnessOf(track), -21.37);
    QVERIFY(g.lib.normalizeOf(track));
    QCOMPARE(g.engine.loudnessTarget(), -23.0);
    QCOMPARE(g.engine.trimFor(track), -23.0f + 21.37f);
    QCOMPARE(g.presets.presetName(0), QStringLiteral("Prólogo"));
    QCOMPARE(g.presets.presetColor(0), QColor(QStringLiteral("#123456")));
    QCOMPARE(g.presets.presetName(1), PresetManager::defaultPresetName(1));
    QCOMPARE(g.cues.count(), 1);
    QCOMPARE(g.cues.cueAt(0).targetDb, -6.0);
    QVERIFY(!g.presets.presetDirty(0));
}

QTEST_MAIN(TstSession)
#include "tst_session.moc"
