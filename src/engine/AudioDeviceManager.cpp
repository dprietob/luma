// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "AudioDeviceManager.h"

#include <QJsonArray>
#include <QVariantMap>

#include <algorithm>

namespace {
OutputRoute defaultRoute(int bus)
{
    // Como en Luma 1.x: MAIN en 1-2 del principal y AUX en 1-2 del segundo
    // dispositivo; las demás, apagadas.
    if (bus == 0) return { 0, 0 };
    if (bus == 1) return { 1, 0 };
    return {};
}
}

AudioDeviceManager::AudioDeviceManager(IAudioBackend* backend, QObject* parent)
    : QObject(parent)
    , m_backend(backend)
{
    Q_ASSERT_X(m_backend != nullptr, "AudioDeviceManager", "backend must be injected");
    m_levels.fill(0.0f, 2 * k_BusCount);
    resetOutputs();
    connect(m_backend, &IAudioBackend::outputBusVuReady, this, &AudioDeviceManager::onBusVu);
}

QVariantList AudioDeviceManager::outputDevices() const { return m_outputDevices; }
QString AudioDeviceManager::mainOutput() const { return m_mainOutput; }
QString AudioDeviceManager::auxOutput() const { return m_auxOutput; }

void AudioDeviceManager::setMainOutput(const QString& name)
{
    if (m_mainOutput == name) return;
    m_mainOutput = name;
    applyToBackend();
    emit mainOutputChanged();
    emit outputsChanged(); // cambian los destinos posibles
}

void AudioDeviceManager::setAuxOutput(const QString& name)
{
    if (m_auxOutput == name) return;
    m_auxOutput = name;
    applyToBackend();
    emit auxOutputChanged();
    emit outputsChanged();
}

// --- Sistema de audio y bloque ---

QStringList AudioDeviceManager::hostApis() const { return m_backend->hostApis(); }
QString AudioDeviceManager::hostApi() const { return m_hostApi; }
int AudioDeviceManager::bufferFrames() const { return m_bufferFrames; }

void AudioDeviceManager::setHostApi(const QString& api)
{
    if (m_hostApi == api) return;
    m_hostApi = api;
    m_backend->setHostApi(api);
    // Los dispositivos de otro sistema dejan de valer: vuelven al de por
    // defecto si no están en la lista nueva.
    reloadList();
    if (!hasDevice(m_mainOutput)) setMainOutput(QString());
    if (!hasDevice(m_auxOutput)) setAuxOutput(QString());
    applyToBackend();
    emit hostApiChanged();
}

void AudioDeviceManager::setBufferFrames(int frames)
{
    frames = frames <= 0 ? 0 : std::clamp(frames, 32, 4096);
    if (m_bufferFrames == frames) return;
    m_bufferFrames = frames;
    m_backend->setBufferFrames(frames);
    emit bufferFramesChanged();
}

// --- Dispositivos ---

void AudioDeviceManager::refresh()
{
    m_backend->refreshDevices();
    reloadList();
    applyToBackend();
}

void AudioDeviceManager::reloadList()
{
    m_outputDevices.clear();
    const QList<AudioDeviceInfo> devices = m_backend->outputDevices();
    for (const AudioDeviceInfo& d : devices) {
        QVariantMap entry;
        entry[QStringLiteral("index")] = d.index;
        entry[QStringLiteral("name")] = d.name;
        entry[QStringLiteral("channels")] = d.channels;
        entry[QStringLiteral("hostApi")] = d.hostApi;
        m_outputDevices.append(entry);
    }
    emit outputDevicesChanged();
    emit outputsChanged();
}

void AudioDeviceManager::applySaved(const QString& mainName, const QString& auxName)
{
    refresh();
    if (hasDevice(mainName) && hasDevice(auxName)) {
        setMainOutput(mainName);
        setAuxOutput(auxName);
    } else {
        setMainOutput(QString());
        setAuxOutput(QString());
    }
}

void AudioDeviceManager::applyToBackend() const
{
    m_backend->setOutputDevices(indexForName(m_mainOutput), indexForName(m_auxOutput));
}

int AudioDeviceManager::indexForName(const QString& name) const
{
    if (name.isEmpty()) return -1;
    for (const QVariant& v : m_outputDevices) {
        const QVariantMap entry = v.toMap();
        if (entry.value(QStringLiteral("name")).toString() == name)
            return entry.value(QStringLiteral("index")).toInt();
    }
    return -1;
}

int AudioDeviceManager::channelsFor(const QString& name) const
{
    // Sin nombre se usa el dispositivo por defecto, del que no se conocen los
    // canales: se ofrecen solo 1-2.
    if (name.isEmpty()) return 2;
    for (const QVariant& v : m_outputDevices) {
        const QVariantMap entry = v.toMap();
        if (entry.value(QStringLiteral("name")).toString() == name)
            return std::max(2, entry.value(QStringLiteral("channels")).toInt());
    }
    return 2;
}

bool AudioDeviceManager::hasDevice(const QString& name) const
{
    if (name.isEmpty()) return true;
    for (const QVariant& v : m_outputDevices) {
        if (v.toMap().value(QStringLiteral("name")).toString() == name) return true;
    }
    return false;
}

// --- Buses de salida ---

QString AudioDeviceManager::defaultOutputName(int bus)
{
    if (bus == 0) return QStringLiteral("MAIN");
    if (bus == 1) return QStringLiteral("AUX");
    return QStringLiteral("OUT %1").arg(bus + 1);
}

void AudioDeviceManager::resetOutputs()
{
    m_routing.clear();
    m_names.clear();
    for (int b = 0; b < k_BusCount; ++b) {
        m_routing.append(defaultRoute(b));
        m_names.append(defaultOutputName(b));
    }
    applyRouting();
    emit outputsChanged();
}

bool AudioDeviceManager::fits(int route, int pair) const
{
    if (route < 0) return false;
    if (route == 1 && m_auxOutput.isEmpty()) return false; // no hay segundo dispositivo
    return 2 * pair + 2 <= channelsFor(route == 0 ? m_mainOutput : m_auxOutput);
}

QString AudioDeviceManager::destinationLabel(int route, int pair) const
{
    if (route < 0) return tr("Off (plays through MAIN)");
    const QString channels = QStringLiteral("%1-%2").arg(2 * pair + 1).arg(2 * pair + 2);
    return route == 0 ? tr("Main device · %1").arg(channels)
                      : tr("Second device · %1").arg(channels);
}

QVariantList AudioDeviceManager::outputs() const
{
    QVariantList list;
    for (int b = 0; b < k_BusCount; ++b) {
        const OutputRoute r = m_routing.at(b);
        QVariantMap entry;
        entry[QStringLiteral("bus")] = b;
        entry[QStringLiteral("name")] = m_names.at(b);
        entry[QStringLiteral("route")] = r.route;
        entry[QStringLiteral("pair")] = r.pair;
        entry[QStringLiteral("live")] = b == 0 || fits(r.route, r.pair);
        entry[QStringLiteral("destination")] = destinationLabel(r.route, r.pair);
        list.append(entry);
    }
    return list;
}

QStringList AudioDeviceManager::outputNames() const { return m_names; }

QVariantList AudioDeviceManager::destinations() const
{
    QVariantList list;
    const auto add = [&list, this](int route, int pair) {
        QVariantMap entry;
        entry[QStringLiteral("route")] = route;
        entry[QStringLiteral("pair")] = pair;
        entry[QStringLiteral("label")] = destinationLabel(route, pair);
        list.append(entry);
    };
    add(-1, 0);
    for (int route = 0; route < 2; ++route) {
        if (route == 1 && m_auxOutput.isEmpty()) break;
        const int pairs =
            std::min(k_BusCount, channelsFor(route == 0 ? m_mainOutput : m_auxOutput) / 2);
        for (int p = 0; p < pairs; ++p) add(route, p);
    }
    return list;
}

void AudioDeviceManager::setOutputName(int bus, const QString& name)
{
    if (bus < 0 || bus >= k_BusCount) return;
    const QString trimmed = name.trimmed();
    const QString clean = trimmed.isEmpty() ? defaultOutputName(bus) : trimmed.left(24);
    if (m_names.at(bus) == clean) return;
    m_names[bus] = clean;
    emit outputsChanged();
}

void AudioDeviceManager::setOutputDestination(int bus, int route, int pair)
{
    if (bus < 0 || bus >= k_BusCount) return;
    OutputRoute r { std::clamp(route, -1, 1), std::clamp(pair, 0, k_BusCount - 1) };
    if (bus == 0) r.route = 0; // MAIN no se apaga ni cambia de dispositivo
    if (r.route < 0) r.pair = 0;
    if (m_routing.at(bus) == r) return;
    m_routing[bus] = r;
    applyRouting();
    emit outputsChanged();
}

void AudioDeviceManager::applyRouting() { m_backend->setOutputRouting(m_routing); }

QVariantList AudioDeviceManager::outputLevels() const
{
    QVariantList list;
    list.reserve(m_levels.size());
    for (float v : m_levels) list.append(v);
    return list;
}

void AudioDeviceManager::onBusVu(int bus, float left, float right)
{
    if (bus < 0 || bus >= k_BusCount) return;
    m_levels[2 * bus] = left;
    m_levels[2 * bus + 1] = right;
    // El backend avisa primero de los buses extra y al final de MAIN.
    if (bus == 0) emit outputLevelsChanged();
}

QJsonObject AudioDeviceManager::toJson() const
{
    QJsonObject outs;
    outs[QStringLiteral("main")] = m_mainOutput;
    outs[QStringLiteral("aux")] = m_auxOutput;
    QJsonArray buses;
    for (int b = 0; b < k_BusCount; ++b) {
        buses.append(QJsonObject { { QStringLiteral("name"), m_names.at(b) },
                                   { QStringLiteral("route"), m_routing.at(b).route },
                                   { QStringLiteral("pair"), m_routing.at(b).pair } });
    }
    outs[QStringLiteral("buses")] = buses;
    return outs;
}

void AudioDeviceManager::applyJson(const QJsonObject& outs)
{
    applySaved(outs.value(QStringLiteral("main")).toString(),
               outs.value(QStringLiteral("aux")).toString());
    const QJsonArray buses = outs.value(QStringLiteral("buses")).toArray();
    m_routing.clear();
    m_names.clear();
    for (int b = 0; b < k_BusCount; ++b) {
        const OutputRoute fallback = defaultRoute(b);
        const QJsonObject o = b < buses.size() ? buses.at(b).toObject() : QJsonObject();
        OutputRoute r { o.value(QStringLiteral("route")).toInt(fallback.route),
                        o.value(QStringLiteral("pair")).toInt(fallback.pair) };
        r.route = b == 0 ? 0 : std::clamp(r.route, -1, 1);
        r.pair = std::clamp(r.pair, 0, k_BusCount - 1);
        m_routing.append(r);
        const QString name = o.value(QStringLiteral("name")).toString().trimmed();
        m_names.append(name.isEmpty() ? defaultOutputName(b) : name.left(24));
    }
    applyRouting();
    emit outputsChanged();
}
