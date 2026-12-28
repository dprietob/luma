// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "SessionManager.h"

#include "AudioDeviceManager.h"
#include "AudioEngine.h"
#include "PresetManager.h"
#include "TrackLibrary.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <functional>

Q_LOGGING_CATEGORY(lcSession, "luma.session")

SessionManager::SessionManager(TrackLibrary* trackLibrary, PresetManager* presetManager,
                               QString sessionFilePath, QObject* parent)
    : QObject(parent)
    , m_trackLibrary(trackLibrary)
    , m_presetManager(presetManager)
    , m_filePath(sessionFilePath.isEmpty() ? defaultSessionFilePath() : std::move(sessionFilePath))
{
    Q_ASSERT_X(m_trackLibrary && m_presetManager, "SessionManager",
               "all dependencies must be injected");

    connect(m_presetManager, &PresetManager::loadProgressChanged, this, [this]() {
        if (m_loadingProject) setLoadProgress(0.5 + 0.5 * m_presetManager->loadProgress());
    });
}

qreal SessionManager::loadProgress() const { return m_loadProgress; }

void SessionManager::setLoadProgress(qreal progress)
{
    const qreal clamped = std::clamp(progress, 0.0, 1.0);
    if (qFuzzyCompare(m_loadProgress, clamped)) return;
    m_loadProgress = clamped;
    emit loadProgressChanged();
}

void SessionManager::setAudioDeviceManager(AudioDeviceManager* audioDevices)
{
    m_audioDevices = audioDevices;
}

void SessionManager::setCueList(CueList* cues) { m_cues = cues; }

void SessionManager::setAudioEngine(AudioEngine* engine) { m_engine = engine; }

void SessionManager::setFlowManager(FlowManager* flowManager) { m_flowManager = flowManager; }

void SessionManager::setFilePath(const QString& filePath) { m_filePath = filePath; }

void SessionManager::setProjectDir(const QString& projectDir) { m_projectDir = projectDir; }

QString SessionManager::sessionFilePath() const { return m_filePath; }

namespace {
QString toRelative(const QDir& dir, const QString& path)
{
    if (path.isEmpty()) return path;
    const QString abs = QFileInfo(path).absoluteFilePath();
    const QString base = dir.absolutePath() + QLatin1Char('/');
    return abs.startsWith(base) ? dir.relativeFilePath(abs) : path;
}

QString toAbsolute(const QDir& dir, const QString& path)
{
    if (path.isEmpty() || QFileInfo(path).isAbsolute()) return path;
    return QDir::cleanPath(dir.absoluteFilePath(path));
}

void mapChannelPaths(QJsonObject& root, const std::function<QString(const QString&)>& fn)
{
    QJsonArray tracks = root.value(QStringLiteral("tracks")).toArray();
    for (qsizetype i = 0; i < tracks.size(); ++i) tracks[i] = fn(tracks.at(i).toString());
    root[QStringLiteral("tracks")] = tracks;

    if (root.contains(QStringLiteral("trackDurationsMs"))) {
        const QJsonObject durations = root.value(QStringLiteral("trackDurationsMs")).toObject();
        QJsonObject mapped;
        for (auto it = durations.constBegin(); it != durations.constEnd(); ++it)
            mapped[fn(it.key())] = it.value();
        root[QStringLiteral("trackDurationsMs")] = mapped;
    }

    if (root.contains(QStringLiteral("trackLoudnessLufs"))) {
        const QJsonObject loudness = root.value(QStringLiteral("trackLoudnessLufs")).toObject();
        QJsonObject mapped;
        for (auto it = loudness.constBegin(); it != loudness.constEnd(); ++it)
            mapped[fn(it.key())] = it.value();
        root[QStringLiteral("trackLoudnessLufs")] = mapped;
    }
    if (root.contains(QStringLiteral("trackTags"))) {
        const QJsonObject tags = root.value(QStringLiteral("trackTags")).toObject();
        QJsonObject mapped;
        for (auto it = tags.constBegin(); it != tags.constEnd(); ++it)
            mapped[fn(it.key())] = it.value();
        root[QStringLiteral("trackTags")] = mapped;
    }
    if (root.contains(QStringLiteral("normalizedTracks"))) {
        QJsonArray normalized = root.value(QStringLiteral("normalizedTracks")).toArray();
        for (qsizetype i = 0; i < normalized.size(); ++i)
            normalized[i] = fn(normalized.at(i).toString());
        root[QStringLiteral("normalizedTracks")] = normalized;
    }

    QJsonArray presets = root.value(QStringLiteral("presets")).toArray();
    for (qsizetype p = 0; p < presets.size(); ++p) {
        QJsonObject preset = presets.at(p).toObject();
        QJsonArray channels = preset.value(QStringLiteral("channels")).toArray();
        for (qsizetype c = 0; c < channels.size(); ++c) {
            QJsonObject channel = channels.at(c).toObject();
            if (channel.contains(QStringLiteral("filePath")))
                channel[QStringLiteral("filePath")] =
                    fn(channel.value(QStringLiteral("filePath")).toString());
            channels[c] = channel;
        }
        preset[QStringLiteral("channels")] = channels;
        presets[p] = preset;
    }
    root[QStringLiteral("presets")] = presets;
}
}

void SessionManager::relativizeRoot(QJsonObject& root) const
{
    if (m_projectDir.isEmpty()) return;
    const QDir dir(m_projectDir);
    mapChannelPaths(root, [&dir](const QString& p) { return toRelative(dir, p); });
}

void SessionManager::absolutizeRoot(QJsonObject& root) const
{
    if (m_projectDir.isEmpty()) return;
    const QDir dir(m_projectDir);
    mapChannelPaths(root, [&dir](const QString& p) { return toAbsolute(dir, p); });
}

// --- Serialización ---

QJsonObject SessionManager::toJson() const
{
    QJsonObject root;

    QJsonArray libraryPaths;
    const QStringList paths = m_trackLibrary->libraryPaths();
    for (const QString& p : paths) libraryPaths.append(p);
    root[QStringLiteral("trackLibraryPaths")] = libraryPaths;

    QJsonArray tracks;
    const QStringList trackPaths = m_trackLibrary->trackPaths();
    for (const QString& p : trackPaths) tracks.append(p);
    root[QStringLiteral("tracks")] = tracks;

    // Duraciones guardadas: al abrir el proyecto no hay que volver a medirlas.
    QJsonObject durations;
    const QHash<QString, int> known = m_trackLibrary->trackDurations();
    for (auto it = known.constBegin(); it != known.constEnd(); ++it)
        durations[it.key()] = it.value();
    root[QStringLiteral("trackDurationsMs")] = durations;

    // Sonoridad medida (para no volver a medirla) y pistas normalizadas.
    QJsonObject loudness;
    const QHash<QString, double> measured = m_trackLibrary->trackLoudness();
    for (auto it = measured.constBegin(); it != measured.constEnd(); ++it)
        loudness[it.key()] = std::round(it.value() * 100.0) / 100.0;
    root[QStringLiteral("trackLoudnessLufs")] = loudness;
    root[QStringLiteral("normalizedTracks")] =
        QJsonArray::fromStringList(m_trackLibrary->normalizedTracks());
    QJsonObject tags;
    const QHash<QString, QStringList> trackTags = m_trackLibrary->trackTags();
    for (auto it = trackTags.constBegin(); it != trackTags.constEnd(); ++it)
        tags[it.key()] = QJsonArray::fromStringList(it.value());
    root[QStringLiteral("trackTags")] = tags;
    if (m_engine) {
        root[QStringLiteral("loudnessTarget")] = m_engine->loudnessTarget();
        root[QStringLiteral("panLaw")] = m_engine->panLaw();
    }

    const QJsonObject presets = m_presetManager->toJson();
    for (auto it = presets.constBegin(); it != presets.constEnd(); ++it)
        root[it.key()] = it.value();

    if (m_audioDevices) root[QStringLiteral("audioOutputs")] = m_audioDevices->toJson();

    if (m_flowManager) root[QStringLiteral("flows")] = m_flowManager->toJson();
    if (m_cues) root[QStringLiteral("cues")] = m_cues->toJson();

    return root;
}

void SessionManager::applyJson(const QJsonObject& root)
{
    m_loadingProject = true;
    setLoadProgress(0.0);

    m_trackLibrary->clear();

    const QJsonArray libraryPaths = root[QStringLiteral("trackLibraryPaths")].toArray();
    for (const QJsonValue& v : libraryPaths) m_trackLibrary->scanDirectory(v.toString());
    // Sin processEvents: restaurar pistas ya no decodifica ni mide duraciones
    // en el hilo principal (las que falten se miden en segundo plano).
    const QJsonArray tracks = root[QStringLiteral("tracks")].toArray();
    const QJsonObject durations = root.value(QStringLiteral("trackDurationsMs")).toObject();
    for (const QJsonValue& v : tracks) {
        const QString path = v.toString();
        m_trackLibrary->restoreTrack(
            path, durations.contains(path) ? durations.value(path).toInt(-1) : -1);
    }
    const QJsonObject loudness = root.value(QStringLiteral("trackLoudnessLufs")).toObject();
    for (auto it = loudness.constBegin(); it != loudness.constEnd(); ++it)
        m_trackLibrary->setLoudness(it.key(), it.value().toDouble());
    for (const QJsonValue& v : root.value(QStringLiteral("normalizedTracks")).toArray())
        m_trackLibrary->setNormalize(v.toString(), true);
    const QJsonObject tags = root.value(QStringLiteral("trackTags")).toObject();
    for (auto it = tags.constBegin(); it != tags.constEnd(); ++it) {
        QStringList list;
        for (const QJsonValue& v : it.value().toArray()) list << v.toString();
        m_trackLibrary->setTags(it.key(), list);
    }
    if (m_engine) {
        m_engine->setLoudnessTarget(root.value(QStringLiteral("loudnessTarget"))
                                        .toDouble(AudioEngine::k_DefaultLoudnessTarget));
        m_engine->setPanLaw(root.value(QStringLiteral("panLaw")).toInt(0));
    }
    setLoadProgress(0.5);

    if (m_audioDevices) {
        m_audioDevices->applyJson(root.value(QStringLiteral("audioOutputs")).toObject());
    }

    if (m_flowManager) m_flowManager->applyJson(root.value(QStringLiteral("flows")).toArray());
    if (m_cues) m_cues->applyJson(root.value(QStringLiteral("cues")).toArray());

    if (root.contains(QStringLiteral("presets"))) {
        m_presetManager->applyJson(root);
    } else {
        QJsonArray presets;
        presets.append(root);
        QJsonObject migrated;
        migrated[QStringLiteral("presets")] = presets;
        migrated[QStringLiteral("activePreset")] = 0;
        m_presetManager->applyJson(migrated);
    }

    setLoadProgress(1.0);
    m_loadingProject = false;
}

// --- E/S en disco ---

bool SessionManager::save()
{
    const QFileInfo info(m_filePath);
    const QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        const QString msg =
            tr("Could not create the configuration directory: %1").arg(dir.absolutePath());
        qCWarning(lcSession).noquote() << msg;
        emit errorOccurred(msg);
        return false;
    }

    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        const QString msg = tr("Could not write the session: %1").arg(file.errorString());
        qCWarning(lcSession).noquote() << msg;
        emit errorOccurred(msg);
        return false;
    }

    file.write(serialize());
    if (!file.commit()) {
        const QString msg = tr("Could not save the session: %1").arg(file.errorString());
        qCWarning(lcSession).noquote() << msg;
        emit errorOccurred(msg);
        return false;
    }

    m_presetManager->markAllClean();
    qCInfo(lcSession).noquote() << "Session saved to" << m_filePath;
    emit saved();
    return true;
}

QByteArray SessionManager::serialize() const
{
    QJsonObject root = toJson();
    root[QStringLiteral("schemaVersion")] = k_SchemaVersion;
    relativizeRoot(root);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool SessionManager::writeCopy(const QString& filePath)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(serialize());
    return file.commit();
}

bool SessionManager::load()
{
    QFile file(m_filePath);
    if (!file.exists()) {
        qCInfo(lcSession).noquote()
            << "No hay sesión previa; se usan los valores por defecto:" << m_filePath;
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        const QString msg = tr("Could not read the session: %1").arg(file.errorString());
        qCWarning(lcSession).noquote() << msg;
        emit errorOccurred(msg);
        return false;
    }

    QJsonParseError parseError {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString msg = tr("Corrupt session (%1); ignoring it.").arg(parseError.errorString());
        qCWarning(lcSession).noquote() << msg;
        emit errorOccurred(msg);
        return false;
    }

    QJsonObject root = doc.object();
    QString migrateError;
    const bool legacy = root.value(QStringLiteral("schemaVersion")).toInt(1) < 2;
    const QStringList removed = legacy ? removedEffectChannels(root) : QStringList();
    if (!migrateToCurrent(root, &migrateError)) {
        qCWarning(lcSession).noquote() << migrateError;
        emit errorOccurred(migrateError);
        return false;
    }
    absolutizeRoot(root);
    applyJson(root);
    if (!removed.isEmpty()) {
        const QString notice =
            tr("This project comes from Luma 1.0 and used delay or distortion, which Luma 2.0 "
               "no longer has. These channels will sound different: %1")
                .arg(removed.join(QStringLiteral(", ")));
        qCWarning(lcSession).noquote() << notice;
        emit noticeOccurred(notice);
    }
    qCInfo(lcSession).noquote() << "Session loaded from" << m_filePath;
    return true;
}

bool SessionManager::migrateToCurrent(QJsonObject& root, QString* errorOut)
{
    int version = root.value(QStringLiteral("schemaVersion")).toInt(1);
    if (version > k_SchemaVersion) {
        if (errorOut)
            *errorOut = tr("This project was saved by a newer version of Luma (format %1); "
                           "this version supports up to format %2.")
                            .arg(version)
                            .arg(k_SchemaVersion);
        return false;
    }
    if (version < 1) version = 1;

    // Cada paso lleva el documento de la versión N a la N+1. Al subir
    // k_SchemaVersion se añade aquí el paso correspondiente.
    while (version < k_SchemaVersion) {
        switch (version) {
        case 1:
            // 1 → 2: lo nuevo tiene valores por defecto (sin cues, sin
            // normalizar, presets con su nombre por defecto). Los volúmenes de
            // 1.0 (0…1) siguen siendo válidos.
            if (!root.contains(QStringLiteral("cues"))) root[QStringLiteral("cues")] = QJsonArray();
            // Los proyectos de la 1.0 siguen panoramizando como entonces
            // (balance lineal), para que una mezcla hecha suene igual.
            if (!root.contains(QStringLiteral("panLaw"))) root[QStringLiteral("panLaw")] = 1;
            break;
        default: break;
        }
        ++version;
    }

    root[QStringLiteral("schemaVersion")] = k_SchemaVersion;
    return true;
}

QStringList SessionManager::removedEffectChannels(const QJsonObject& root)
{
    QStringList out;
    const QJsonArray presets = root.value(QStringLiteral("presets")).toArray();
    for (qsizetype p = 0; p < presets.size(); ++p) {
        const QJsonArray channels =
            presets.at(p).toObject().value(QStringLiteral("channels")).toArray();
        for (const QJsonValue& v : channels) {
            const QJsonObject c = v.toObject();
            const QJsonObject fx = c.value(QStringLiteral("effects")).toObject();
            if (!fx.value(QStringLiteral("delayEnabled")).toBool() &&
                !fx.value(QStringLiteral("distortionEnabled")).toBool())
                continue;
            const QString name = c.value(QStringLiteral("name")).toString();
            const QString label = QStringLiteral("P%1 %2").arg(p + 1).arg(
                name.isEmpty() ? QString::number(c.value(QStringLiteral("id")).toInt() + 1) : name);
            if (!out.contains(label)) out << label;
        }
    }
    return out;
}

QString SessionManager::defaultSessionFilePath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return QDir(base).filePath(QStringLiteral("luma/session.json"));
}
