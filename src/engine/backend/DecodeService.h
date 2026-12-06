// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include "backend/AudioFileDecoder.h"

#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <functional>
#include <memory>

// Decodificación en segundo plano con caché (fase 2 del plan 2.0).
//
// Decodifica, remuestrea a la frecuencia de salida y calcula la forma de onda
// en un pool de hilos propio, fuera del hilo de la interfaz y del de audio.
// Varias peticiones del mismo archivo comparten un único trabajo. La caché
// (LRU por bytes) tiene su propio mutex y puede usarse desde cualquier hilo.
// Los avisos de fin y progreso se entregan en el hilo del servicio (el
// principal), nunca en el hilo que decodifica.
class DecodeService final : public QObject
{
    Q_OBJECT

public:
    using Audio = std::shared_ptr<const DecodedAudio>;
    using Done = std::function<void(const Audio& audio, const QString& error)>;
    using ProgressFn = std::function<void(double progress)>;

    explicit DecodeService(QObject* parent = nullptr);
    ~DecodeService() override;

    // Si el archivo está en caché, lo devuelve; si no, nullptr. No decodifica.
    [[nodiscard]] Audio cached(const QString& filePath, int sampleRate);

    // Decodifica en el hilo que llama (o devuelve la copia en caché).
    [[nodiscard]] Audio decodeSync(const QString& filePath, int sampleRate, QString* error);

    // Pide el archivo en segundo plano. `done` se llama siempre una vez, en el
    // hilo del servicio; si el audio ya está en caché, en la siguiente vuelta
    // del bucle de eventos. `progress` es opcional.
    void decodeAsync(const QString& filePath, int sampleRate, Done done, ProgressFn progress = {});

    void setCacheBytes(qint64 bytes);
    [[nodiscard]] qint64 cacheBytes() const;
    [[nodiscard]] int pendingJobs() const;

    // Espera a que terminen los trabajos en curso (tests y cierre).
    void waitForIdle();

private:
    struct Job
    {
        QList<Done> done;
        QList<ProgressFn> progress;
    };

    [[nodiscard]] static QString keyFor(const QString& filePath, int sampleRate);
    Audio lookupLocked(const QString& key);
    void storeLocked(const QString& key, const Audio& audio);
    void evictLocked();
    void finishJob(const QString& key, const Audio& audio, const QString& error);
    void reportProgress(const QString& key, double progress);

    QThreadPool m_pool;

    mutable QMutex m_cacheMutex;
    QHash<QString, Audio> m_cache;
    QList<QString> m_cacheOrder;
    qint64 m_cacheBytes { 0 };
    qint64 m_cacheMaxBytes { 512LL * 1024 * 1024 };

    // Solo hilo del servicio.
    QHash<QString, Job> m_jobs;
};
