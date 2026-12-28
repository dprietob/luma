// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <limits>

#include <QAbstractListModel>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

class TrackLibrary final : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Roles {
        FilePathRole = Qt::UserRole + 1,
        FileNameRole,
        DurationMsRole,
        FormatRole,
        MissingRole,
        LoudnessRole,  // LUFS integrados (NaN si aún no se han medido)
        NormalizeRole, // normalizar la sonoridad de esta pista
        TagsRole,      // etiquetas libres (QStringList)
    };
    Q_ENUM(Roles)

    explicit TrackLibrary(QObject* parent = nullptr);
    ~TrackLibrary() override = default;

    // --- QAbstractListModel ---
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;

    void setTrackDir(const QString& trackDir);

    void clear();

    Q_INVOKABLE void scanDirectory(const QString& directoryPath);

    Q_INVOKABLE bool addFile(const QString& filePath);

    Q_INVOKABLE bool addFileFromUrl(const QUrl& url);

    // Restaura una pista de un proyecto guardado. Si el archivo falta, la
    // conserva marcada como `missing` (para recolocarla y no perderla al
    // guardar). Con durationMs >= 0 no vuelve a medir la duración.
    bool restoreTrack(const QString& filePath, int durationMs = -1);

    // Sustituye una pista que falta por `newFile` (copiándolo a la carpeta de
    // pistas del proyecto). Devuelve la ruta nueva o vacío si falla.
    QString relocateTrack(const QString& oldPath, const QString& newFile);

    [[nodiscard]] QStringList missingTracks() const;

    // Sonoridad medida al decodificar (se guarda en el proyecto para no
    // volver a medirla) y normalización por pista.
    void setLoudness(const QString& filePath, double lufs);
    [[nodiscard]] double loudnessOf(const QString& filePath) const;
    Q_INVOKABLE void setNormalize(const QString& filePath, bool normalize);
    [[nodiscard]] Q_INVOKABLE bool normalizeOf(const QString& filePath) const;
    [[nodiscard]] QHash<QString, double> trackLoudness() const;
    [[nodiscard]] QStringList normalizedTracks() const;

    Q_INVOKABLE void setTags(const QString& filePath, const QStringList& tags);
    [[nodiscard]] Q_INVOKABLE QStringList tagsOf(const QString& filePath) const;
    // Todas las etiquetas usadas, ordenadas (para el filtro de la biblioteca).
    [[nodiscard]] Q_INVOKABLE QStringList allTags() const;
    [[nodiscard]] QHash<QString, QStringList> trackTags() const;
    // Duración conocida de cada pista (ms), para guardarla en el proyecto.
    [[nodiscard]] QHash<QString, int> trackDurations() const;
    [[nodiscard]] int durationOf(const QString& filePath) const;

    Q_INVOKABLE bool removeTrack(const QString& filePath);

    [[nodiscard]] QStringList libraryPaths() const;

    [[nodiscard]] QStringList trackPaths() const;

signals:
    void countChanged();
    void durationsChanged();
    void loudnessChanged(const QString& filePath);
    void normalizeChanged(const QString& filePath);
    void tagsChanged();
    void errorOccurred(const QString& message);

private:
    struct Track
    {
        QString filePath;
        QString fileName;
        int durationMs { 0 };
        QString format;
        bool missing { false };
        bool durationKnown { false };
        double loudnessLufs { std::numeric_limits<double>::quiet_NaN() };
        bool normalize { false };
        QStringList tags;
    };

    [[nodiscard]] static bool isSupportedFormat(const QString& suffix);
    [[nodiscard]] static int probeDurationMs(const QString& filePath);
    [[nodiscard]] int indexOfPath(const QString& filePath) const;
    [[nodiscard]] int sortedInsertIndex(const QString& fileName) const;
    [[nodiscard]] QString importIntoTrackDir(const QString& filePath);
    void deleteFromTrackDir(const QString& filePath);
    void insertTrack(Track track);
    bool addFileImpl(const QString& filePath, bool probe);
    bool addFileWithoutProbe(const QString& filePath);
    // Mide la duración en un hilo aparte y actualiza la fila al terminar.
    void probeDurationAsync(const QString& filePath);
    void onDurationProbed(const QString& filePath, int durationMs);

    QVector<Track> m_tracks;
    QStringList m_libraryPaths;
    QString m_trackDir;
};
