// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include "interfaces/IAudioBackend.h"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

// Dispositivos y salidas de audio.
//
// - Sistema de audio (JACK/PipeWire, ALSA… o automático) y tamaño de bloque:
//   son del equipo (los guarda AppSettings).
// - Dispositivo principal y segundo dispositivo opcional, y los buses de
//   salida: MAIN, AUX y OUT 3…8. Cada bus va a un par de canales de uno de los
//   dos dispositivos (o apagado: lo que se le mande suena por MAIN). Son del
//   proyecto: viajan con él.
class AudioDeviceManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList outputDevices READ outputDevices NOTIFY outputDevicesChanged FINAL)
    Q_PROPERTY(QString mainOutput READ mainOutput WRITE setMainOutput NOTIFY mainOutputChanged FINAL)
    Q_PROPERTY(QString auxOutput READ auxOutput WRITE setAuxOutput NOTIFY auxOutputChanged FINAL)
    Q_PROPERTY(QStringList hostApis READ hostApis NOTIFY outputDevicesChanged FINAL)
    Q_PROPERTY(QString hostApi READ hostApi WRITE setHostApi NOTIFY hostApiChanged FINAL)
    Q_PROPERTY(int bufferFrames READ bufferFrames WRITE setBufferFrames NOTIFY bufferFramesChanged FINAL)
    // Buses: [{ bus, name, route, pair, live, destination }]
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged FINAL)
    // Nombres de los buses, en orden (para elegir la salida de un canal).
    Q_PROPERTY(QStringList outputNames READ outputNames NOTIFY outputsChanged FINAL)
    // Destinos posibles: [{ route, pair, label }] (route −1: apagado).
    Q_PROPERTY(QVariantList destinations READ destinations NOTIFY outputsChanged FINAL)
    // Picos de cada bus (izquierda, derecha, …) desde el último aviso, lineal.
    Q_PROPERTY(QVariantList outputLevels READ outputLevels NOTIFY outputLevelsChanged FINAL)

public:
    static constexpr int k_BusCount = 8;

    explicit AudioDeviceManager(IAudioBackend* backend, QObject* parent = nullptr);

    [[nodiscard]] QVariantList outputDevices() const;
    [[nodiscard]] QString mainOutput() const;
    [[nodiscard]] QString auxOutput() const;

    void setMainOutput(const QString& name);
    void setAuxOutput(const QString& name);

    [[nodiscard]] QStringList hostApis() const;
    [[nodiscard]] QString hostApi() const;
    void setHostApi(const QString& api);
    [[nodiscard]] int bufferFrames() const;
    void setBufferFrames(int frames);

    [[nodiscard]] QVariantList outputs() const;
    [[nodiscard]] QStringList outputNames() const;
    [[nodiscard]] QVariantList destinations() const;
    [[nodiscard]] QVariantList outputLevels() const;
    [[nodiscard]] QList<OutputRoute> routing() const { return m_routing; }

    Q_INVOKABLE void setOutputName(int bus, const QString& name);
    // route −1 apaga el bus (no vale para MAIN).
    Q_INVOKABLE void setOutputDestination(int bus, int route, int pair);
    [[nodiscard]] static QString defaultOutputName(int bus);

    // Vuelve a buscar dispositivos reiniciando PortAudio: corta el audio un
    // instante (solo así aparecen los que se han conectado después).
    Q_INVOKABLE void refresh();
    // Relee la lista que ya conoce PortAudio, sin tocar las salidas (sin cortes).
    Q_INVOKABLE void reloadList();

    void applySaved(const QString& mainName, const QString& auxName);
    // Salidas del proyecto (dispositivos y buses) a JSON y de vuelta. Un
    // proyecto de antes de la 2.0 solo trae main y aux.
    [[nodiscard]] QJsonObject toJson() const;
    void applyJson(const QJsonObject& outputs);
    void resetOutputs();

signals:
    void outputDevicesChanged();
    void mainOutputChanged();
    void auxOutputChanged();
    void hostApiChanged();
    void bufferFramesChanged();
    void outputsChanged();
    void outputLevelsChanged();

private:
    void applyToBackend() const;
    void applyRouting();
    void onBusVu(int bus, float left, float right);
    [[nodiscard]] int indexForName(const QString& name) const;
    [[nodiscard]] int channelsFor(const QString& name) const;
    [[nodiscard]] bool hasDevice(const QString& name) const;
    [[nodiscard]] QString destinationLabel(int route, int pair) const;
    [[nodiscard]] bool fits(int route, int pair) const;

    IAudioBackend* m_backend;
    QVariantList m_outputDevices;
    QString m_mainOutput;
    QString m_auxOutput;
    QString m_hostApi;
    int m_bufferFrames { 0 };
    QList<OutputRoute> m_routing;
    QStringList m_names;
    QList<float> m_levels;
};
