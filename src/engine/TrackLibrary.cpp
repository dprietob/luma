// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "TrackLibrary.h"

#include <cmath>

#include "backend/AudioFileDecoder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QLoggingCategory>
#include <QPointer>
#include <QThreadPool>

Q_LOGGING_CATEGORY(lcTrackLibrary, "luma.tracklibrary")

namespace {
const QStringList k_SupportedSuffixes { QStringLiteral("wav"), QStringLiteral("mp3"),
                                        QStringLiteral("ogg"), QStringLiteral("flac") };
}

TrackLibrary::TrackLibrary(QObject* parent)
    : QAbstractListModel(parent)
{}

int TrackLibrary::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_tracks.size();
}

QVariant TrackLibrary::data(const QModelIndex& index, int role) const
{
    if (index.row() < 0 || index.row() >= m_tracks.size()) return {};
    const Track& t = m_tracks.at(index.row());
    switch (role) {
    case FilePathRole: return t.filePath;
    case FileNameRole: return t.fileName;
    case DurationMsRole: return t.durationMs;
    case FormatRole: return t.format;
    case MissingRole: return t.missing;
    case LoudnessRole: return t.loudnessLufs;
    case NormalizeRole: return t.normalize;
    case TagsRole: return t.tags;
    default: return {};
    }
}

QHash<int, QByteArray> TrackLibrary::roleNames() const
{
    return {
        { FilePathRole, "filePath" },     { FileNameRole, "fileName" },
        { DurationMsRole, "durationMs" }, { FormatRole, "format" },
        { MissingRole, "missing" },       { LoudnessRole, "loudnessLufs" },
        { NormalizeRole, "normalize" },   { TagsRole, "tags" },
    };
}

int TrackLibrary::count() const { return m_tracks.size(); }

void TrackLibrary::setTrackDir(const QString& trackDir) { m_trackDir = trackDir; }

void TrackLibrary::clear()
{
    if (m_tracks.isEmpty() && m_libraryPaths.isEmpty()) return;
    beginResetModel();
    m_tracks.clear();
    m_libraryPaths.clear();
    endResetModel();
    emit countChanged();
}

QString TrackLibrary::importIntoTrackDir(const QString& filePath)
{
    const QFileInfo source(filePath);
    QDir dir(m_trackDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        qCWarning(lcTrackLibrary) << "could not create track dir:" << m_trackDir;
        emit errorOccurred(tr("Could not create the tracklist directory: %1").arg(m_trackDir));
        return {};
    }

    const QString base = source.completeBaseName();
    const QString suffix = source.suffix();
    QString dest = dir.absoluteFilePath(source.fileName());
    int n = 1;
    while (QFileInfo::exists(dest) &&
           QFileInfo(dest).absoluteFilePath() != source.absoluteFilePath()) {
        dest = dir.absoluteFilePath(QStringLiteral("%1-%2.%3").arg(base).arg(n++).arg(suffix));
    }

    if (QFileInfo(dest).absoluteFilePath() == source.absoluteFilePath()) return dest;
    if (!QFile::copy(source.absoluteFilePath(), dest)) {
        qCWarning(lcTrackLibrary) << "could not copy track to:" << dest;
        emit errorOccurred(
            tr("Could not copy the track into the project: %1").arg(source.fileName()));
        return {};
    }
    return dest;
}

QStringList TrackLibrary::libraryPaths() const { return m_libraryPaths; }

QStringList TrackLibrary::trackPaths() const
{
    QStringList paths;
    paths.reserve(m_tracks.size());
    for (const Track& t : m_tracks) paths.append(t.filePath);
    return paths;
}

void TrackLibrary::scanDirectory(const QString& directoryPath)
{
    QDir dir(directoryPath);
    if (!dir.exists()) {
        qCWarning(lcTrackLibrary) << "directory not found:" << directoryPath;
        emit errorOccurred(tr("Directory not found: %1").arg(directoryPath));
        return;
    }
    if (!m_libraryPaths.contains(directoryPath)) {
        m_libraryPaths.append(directoryPath);
    }

    const QFileInfoList entries = dir.entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo& info : entries) {
        addFile(info.absoluteFilePath());
    }
}

bool TrackLibrary::addFile(const QString& filePath) { return addFileImpl(filePath, true); }

bool TrackLibrary::addFileWithoutProbe(const QString& filePath)
{
    return addFileImpl(filePath, false);
}

bool TrackLibrary::addFileImpl(const QString& filePath, bool probe)
{
    QFileInfo info(filePath);
    if (!info.exists() || !isSupportedFormat(info.suffix())) return false;

    if (!m_trackDir.isEmpty()) {
        const QString base = QDir(m_trackDir).absolutePath() + QLatin1Char('/');
        if (!info.absoluteFilePath().startsWith(base)) {
            const QString copied = importIntoTrackDir(info.absoluteFilePath());
            if (copied.isEmpty()) return false;
            info = QFileInfo(copied);
        }
    }

    if (indexOfPath(info.absoluteFilePath()) != -1) return false;

    Track t;
    t.filePath = info.absoluteFilePath();
    t.fileName = info.fileName();
    t.format = info.suffix().toUpper();
    insertTrack(std::move(t));
    if (probe) probeDurationAsync(info.absoluteFilePath());
    return true;
}

void TrackLibrary::insertTrack(Track track)
{
    const int row = sortedInsertIndex(track.fileName);
    beginInsertRows({}, row, row);
    m_tracks.insert(row, std::move(track));
    endInsertRows();
    emit countChanged();
}

bool TrackLibrary::restoreTrack(const QString& filePath, int durationMs)
{
    if (filePath.isEmpty()) return false;
    const QFileInfo info(filePath);
    if (!info.exists()) {
        if (indexOfPath(info.absoluteFilePath()) != -1) return false;
        Track t;
        t.filePath = info.absoluteFilePath();
        t.fileName = info.fileName();
        t.format = info.suffix().toUpper();
        t.missing = true;
        t.durationMs = std::max(0, durationMs);
        t.durationKnown = durationMs >= 0;
        insertTrack(std::move(t));
        qCWarning(lcTrackLibrary) << "track missing:" << filePath;
        return true;
    }
    if (durationMs < 0) return addFile(filePath);

    if (!addFileWithoutProbe(filePath)) return false;
    const int row = indexOfPath(info.absoluteFilePath());
    if (row != -1) {
        m_tracks[row].durationMs = durationMs;
        m_tracks[row].durationKnown = true;
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, { DurationMsRole });
    }
    return true;
}

QString TrackLibrary::relocateTrack(const QString& oldPath, const QString& newFile)
{
    const int row = indexOfPath(oldPath);
    QFileInfo info(newFile);
    if (!info.exists() || !isSupportedFormat(info.suffix())) return {};

    if (!m_trackDir.isEmpty()) {
        const QString base = QDir(m_trackDir).absolutePath() + QLatin1Char('/');
        if (!info.absoluteFilePath().startsWith(base)) {
            const QString copied = importIntoTrackDir(info.absoluteFilePath());
            if (copied.isEmpty()) return {};
            info = QFileInfo(copied);
        }
    }
    const QString newPath = info.absoluteFilePath();

    if (row != -1) {
        beginRemoveRows({}, row, row);
        m_tracks.remove(row);
        endRemoveRows();
        emit countChanged();
    }
    if (indexOfPath(newPath) == -1) {
        Track t;
        t.filePath = newPath;
        t.fileName = info.fileName();
        t.format = info.suffix().toUpper();
        insertTrack(std::move(t));
        probeDurationAsync(newPath);
    }
    qCInfo(lcTrackLibrary) << "relocated" << oldPath << "->" << newPath;
    return newPath;
}

QStringList TrackLibrary::missingTracks() const
{
    QStringList paths;
    for (const Track& t : m_tracks)
        if (t.missing) paths << t.filePath;
    return paths;
}

QHash<QString, int> TrackLibrary::trackDurations() const
{
    QHash<QString, int> durations;
    for (const Track& t : m_tracks)
        if (t.durationKnown) durations.insert(t.filePath, t.durationMs);
    return durations;
}

int TrackLibrary::durationOf(const QString& filePath) const
{
    const int row = indexOfPath(filePath);
    return row == -1 ? 0 : m_tracks.at(row).durationMs;
}

void TrackLibrary::probeDurationAsync(const QString& filePath)
{
    // Medir la duración abre el archivo (y en algunos MP3 lo recorre): fuera
    // del hilo de la interfaz. El resultado vuelve por el bucle de eventos.
    const QPointer<TrackLibrary> self(this);
    QThreadPool::globalInstance()->start([self, filePath]() {
        const int ms = probeDurationMs(filePath);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, filePath, ms]() {
                if (self) self->onDurationProbed(filePath, ms);
            },
            Qt::QueuedConnection);
    });
}

void TrackLibrary::onDurationProbed(const QString& filePath, int durationMs)
{
    const int row = indexOfPath(filePath);
    if (row == -1) return;
    m_tracks[row].durationMs = durationMs;
    m_tracks[row].durationKnown = true;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, { DurationMsRole });
    emit durationsChanged();
}

bool TrackLibrary::addFileFromUrl(const QUrl& url)
{
    if (!url.isLocalFile()) {
        qCWarning(lcTrackLibrary) << "not a local file url:" << url;
        emit errorOccurred(tr("Only local files are supported: %1").arg(url.toString()));
        return false;
    }
    return addFile(url.toLocalFile());
}

void TrackLibrary::setLoudness(const QString& filePath, double lufs)
{
    const int row = indexOfPath(filePath);
    if (row == -1) return;
    Track& t = m_tracks[row];
    if (t.loudnessLufs == lufs) return;
    t.loudnessLufs = lufs;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, { LoudnessRole });
    emit loudnessChanged(t.filePath);
}

double TrackLibrary::loudnessOf(const QString& filePath) const
{
    const int row = indexOfPath(filePath);
    return row == -1 ? std::numeric_limits<double>::quiet_NaN() : m_tracks.at(row).loudnessLufs;
}

void TrackLibrary::setNormalize(const QString& filePath, bool normalize)
{
    const int row = indexOfPath(filePath);
    if (row == -1) return;
    Track& t = m_tracks[row];
    if (t.normalize == normalize) return;
    t.normalize = normalize;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, { NormalizeRole });
    emit normalizeChanged(t.filePath);
}

bool TrackLibrary::normalizeOf(const QString& filePath) const
{
    const int row = indexOfPath(filePath);
    return row != -1 && m_tracks.at(row).normalize;
}

QHash<QString, double> TrackLibrary::trackLoudness() const
{
    QHash<QString, double> out;
    for (const Track& t : m_tracks)
        if (!std::isnan(t.loudnessLufs)) out.insert(t.filePath, t.loudnessLufs);
    return out;
}

QStringList TrackLibrary::normalizedTracks() const
{
    QStringList out;
    for (const Track& t : m_tracks)
        if (t.normalize) out << t.filePath;
    return out;
}

void TrackLibrary::setTags(const QString& filePath, const QStringList& tags)
{
    const int row = indexOfPath(filePath);
    if (row == -1) return;
    QStringList clean;
    for (const QString& t : tags) {
        const QString trimmed = t.trimmed();
        if (!trimmed.isEmpty() && !clean.contains(trimmed, Qt::CaseInsensitive)) clean << trimmed;
    }
    if (m_tracks[row].tags == clean) return;
    m_tracks[row].tags = clean;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, { TagsRole });
    emit tagsChanged();
}

QStringList TrackLibrary::tagsOf(const QString& filePath) const
{
    const int row = indexOfPath(filePath);
    return row == -1 ? QStringList() : m_tracks.at(row).tags;
}

QStringList TrackLibrary::allTags() const
{
    QStringList out;
    for (const Track& t : m_tracks)
        for (const QString& tag : t.tags)
            if (!out.contains(tag, Qt::CaseInsensitive)) out << tag;
    out.sort(Qt::CaseInsensitive);
    return out;
}

QHash<QString, QStringList> TrackLibrary::trackTags() const
{
    QHash<QString, QStringList> out;
    for (const Track& t : m_tracks)
        if (!t.tags.isEmpty()) out.insert(t.filePath, t.tags);
    return out;
}

bool TrackLibrary::removeTrack(const QString& filePath)
{
    const int row = indexOfPath(filePath);
    if (row == -1) return false;

    beginRemoveRows({}, row, row);
    m_tracks.remove(row);
    endRemoveRows();
    emit countChanged();

    deleteFromTrackDir(filePath);
    return true;
}

void TrackLibrary::deleteFromTrackDir(const QString& filePath)
{
    if (m_trackDir.isEmpty()) return;
    const QString base = QDir(m_trackDir).absolutePath() + QLatin1Char('/');
    const QString abs = QFileInfo(filePath).absoluteFilePath();
    if (!abs.startsWith(base)) return;
    if (QFileInfo::exists(abs) && !QFile::remove(abs)) {
        qCWarning(lcTrackLibrary) << "could not delete track file:" << abs;
        emit errorOccurred(tr("Could not delete the track file: %1").arg(abs));
    }
}

bool TrackLibrary::isSupportedFormat(const QString& suffix)
{
    return k_SupportedSuffixes.contains(suffix.toLower());
}

int TrackLibrary::probeDurationMs(const QString& filePath)
{
    return AudioFileDecoder::durationMs(filePath);
}

int TrackLibrary::indexOfPath(const QString& filePath) const
{
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks.at(i).filePath == filePath) return i;
    }
    return -1;
}

int TrackLibrary::sortedInsertIndex(const QString& fileName) const
{
    int row = 0;
    while (row < m_tracks.size() &&
           QString::compare(m_tracks.at(row).fileName, fileName, Qt::CaseInsensitive) < 0) {
        ++row;
    }
    return row;
}
