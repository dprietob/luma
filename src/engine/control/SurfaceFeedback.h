// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Publicador de estado de la mesa de control: nombre, color, estado, tiempo,
// volumen, panorama y recogida de cada tira, y las cuatro líneas de la
// pantalla general. Compara con lo último enviado y manda solo los cambios,
// como mucho 20 veces por segundo. El tiempo (T) solo al cambiar de estado,
// al saltar y cada pocos segundos: la Pico lo interpola mientras suena.

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>

class AudioEngine;
class ControlCommands;
class ControlSurfaceManager;
class CueList;
class PresetManager;
class QTimer;
class SurfaceTransport;

class SurfaceFeedback final : public QObject
{
    Q_OBJECT

public:
    static constexpr int k_IntervalMs = 50;      // 20 por segundo
    static constexpr int k_TimeRefreshMs = 5000; // T periódico mientras suena
    static constexpr int k_TestMs = 4000;

    SurfaceFeedback(ControlSurfaceManager* manager, SurfaceTransport* transport,
                    ControlCommands* commands, AudioEngine* engine, PresetManager* presets,
                    CueList* cues, QObject* parent = nullptr);

    void start(int strips, int brightness);
    void stop();
    // Olvida lo enviado: el siguiente envío manda todo.
    void resend();
    void setBrightness(int level);
    void startTest();
    [[nodiscard]] bool testing() const;

    // Las líneas que se enviarían ahora (sin aplicar la comparación); pruebas.
    [[nodiscard]] QHash<QString, QByteArray> snapshot() const;
    // Envía ya los cambios pendientes (lo llama el temporizador).
    void flush();

private:
    struct TimeSent
    {
        int state { -1 };
        double position { -1.0 };
        int duration { -1 };
        qint64 at { 0 };
    };
    void buildTest(QHash<QString, QByteArray>* out) const;
    [[nodiscard]] QByteArray timeLine(int strip, int channel, int state, bool force);

    ControlSurfaceManager* m_manager;
    SurfaceTransport* m_transport;
    ControlCommands* m_cmd;
    AudioEngine* m_engine;
    PresetManager* m_presets;
    CueList* m_cues;
    QTimer* m_timer { nullptr };
    int m_strips { 8 };
    int m_lastFired { -1 };
    QHash<QString, QByteArray> m_sent;
    QHash<int, TimeSent> m_time;
    QElapsedTimer m_clock;
    QElapsedTimer m_test;
    bool m_testing { false };
};
