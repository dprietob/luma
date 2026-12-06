// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "DecodeService.h"

#include <QLoggingCategory>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <algorithm>

Q_LOGGING_CATEGORY(lcDecodeService, "luma.audio.decode")

DecodeService::DecodeService(QObject* parent)
    : QObject(parent)
{
    // Un hilo por núcleo menos uno (la interfaz y el audio también trabajan),
    // como mucho 4: decodificar es intensivo en memoria más que en CPU.
    const int threads = std::clamp(QThread::idealThreadCount() - 1, 1, 4);
    m_pool.setMaxThreadCount(threads);
    m_pool.setObjectName(QStringLiteral("luma-decode"));
}

DecodeService::~DecodeService() { waitForIdle(); }

QString DecodeService::keyFor(const QString& filePath, int sampleRate)
{
    return filePath + QLatin1Char('@') + QString::number(sampleRate);
}

DecodeService::Audio DecodeService::lookupLocked(const QString& key)
{
    const auto it = m_cache.constFind(key);
    if (it == m_cache.constEnd()) return nullptr;
    m_cacheOrder.removeOne(key);
    m_cacheOrder.prepend(key);
    return it.value();
}

void DecodeService::storeLocked(const QString& key, const Audio& audio)
{
    const auto bytes = static_cast<qint64>(audio->samples.size() * sizeof(float));
    if (m_cache.contains(key)) {
        m_cacheBytes -= static_cast<qint64>(m_cache.value(key)->samples.size() * sizeof(float));
        m_cacheOrder.removeOne(key);
    }
    m_cache.insert(key, audio);
    m_cacheOrder.prepend(key);
    m_cacheBytes += bytes;
    evictLocked();
}

void DecodeService::evictLocked()
{
    while (m_cacheBytes > m_cacheMaxBytes && !m_cacheOrder.isEmpty()) {
        const QString victim = m_cacheOrder.takeLast();
        m_cacheBytes -= static_cast<qint64>(m_cache.value(victim)->samples.size() * sizeof(float));
        m_cache.remove(victim);
    }
}

DecodeService::Audio DecodeService::cached(const QString& filePath, int sampleRate)
{
    QMutexLocker lock(&m_cacheMutex);
    return lookupLocked(keyFor(filePath, sampleRate));
}

DecodeService::Audio DecodeService::decodeSync(const QString& filePath, int sampleRate,
                                               QString* error)
{
    const QString key = keyFor(filePath, sampleRate);
    {
        QMutexLocker lock(&m_cacheMutex);
        if (Audio audio = lookupLocked(key)) return audio;
    }
    std::optional<DecodedAudio> decoded = AudioFileDecoder::decode(filePath, sampleRate, error);
    if (!decoded) return nullptr;
    auto audio = std::make_shared<const DecodedAudio>(std::move(*decoded));
    QMutexLocker lock(&m_cacheMutex);
    storeLocked(key, audio);
    return audio;
}

void DecodeService::decodeAsync(const QString& filePath, int sampleRate, Done done,
                                ProgressFn progress)
{
    const QString key = keyFor(filePath, sampleRate);
    if (Audio audio = cached(filePath, sampleRate)) {
        // Siempre asíncrono para el que llama: el aviso llega después.
        QTimer::singleShot(0, this, [done = std::move(done), audio]() {
            if (done) done(audio, QString());
        });
        return;
    }

    const bool alreadyRunning = m_jobs.contains(key);
    Job& job = m_jobs[key];
    if (done) job.done.append(std::move(done));
    if (progress) job.progress.append(std::move(progress));
    if (alreadyRunning) return;

    const QPointer<DecodeService> self(this);
    m_pool.start([self, key, filePath, sampleRate]() {
        QString error;
        double lastReported = -1.0;
        const auto onProgress = [&](double value) {
            if (value - lastReported < 0.02 && value < 1.0) return;
            lastReported = value;
            if (self)
                QMetaObject::invokeMethod(
                    self.data(),
                    [self, key, value]() {
                        if (self) self->reportProgress(key, value);
                    },
                    Qt::QueuedConnection);
        };
        std::optional<DecodedAudio> decoded =
            AudioFileDecoder::decode(filePath, sampleRate, &error, onProgress);
        Audio audio;
        if (decoded) audio = std::make_shared<const DecodedAudio>(std::move(*decoded));
        if (!self) return;
        QMetaObject::invokeMethod(
            self.data(),
            [self, key, audio, error]() {
                if (self) self->finishJob(key, audio, error);
            },
            Qt::QueuedConnection);
    });
}

void DecodeService::reportProgress(const QString& key, double progress)
{
    const auto it = m_jobs.constFind(key);
    if (it == m_jobs.constEnd()) return;
    for (const ProgressFn& fn : it->progress) fn(progress);
}

void DecodeService::finishJob(const QString& key, const Audio& audio, const QString& error)
{
    if (audio) {
        QMutexLocker lock(&m_cacheMutex);
        storeLocked(key, audio);
    } else {
        qCWarning(lcDecodeService) << "decode failed for" << key << ":" << error;
    }
    const Job job = m_jobs.take(key);
    for (const Done& done : job.done) done(audio, error);
}

void DecodeService::setCacheBytes(qint64 bytes)
{
    QMutexLocker lock(&m_cacheMutex);
    m_cacheMaxBytes = std::max<qint64>(0, bytes);
    evictLocked();
}

qint64 DecodeService::cacheBytes() const
{
    QMutexLocker lock(&m_cacheMutex);
    return m_cacheBytes;
}

int DecodeService::pendingJobs() const { return static_cast<int>(m_jobs.size()); }

void DecodeService::waitForIdle() { m_pool.waitForDone(); }
