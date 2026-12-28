// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Punto de entrada único para todas las acciones sobre la mezcla: la
// interfaz, los atajos de teclado, el control externo (OSC y MIDI) y la mesa
// física llaman aquí y no a los objetos del motor. Cada acción valida sus
// argumentos, la aplica y, si cambia el documento, la registra en el historial
// de deshacer.
//
// Fuera de esta capa quedan las preferencias de la aplicación, los
// dispositivos de audio y las operaciones de archivo del proyecto (abrir,
// guardar, crear), que no son acciones de la mezcla.

#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariant>

#include <functional>

class AudioChannel;
class AudioEngine;
class CueList;
class FlowManager;
class MasterBus;
class PresetManager;
class TrackLibrary;
class UndoManager;

class ControlCommands final : public QObject
{
    Q_OBJECT

    // Canal seleccionado (−1: ninguno); la mesa y los atajos actúan sobre él.
    Q_PROPERTY(int selectedChannel READ selectedChannel NOTIFY selectedChannelChanged FINAL)
    Q_PROPERTY(UndoManager* undo READ undoManager CONSTANT FINAL)
    // Modo función: solo se aceptan las acciones de directo (transporte, faders,
    // mute/solo/PFL, presets, GO, flujos, pánico). Todo lo que edita el proyecto
    // se rechaza venga de donde venga (interfaz, teclado, OSC, MIDI, mesa).
    Q_PROPERTY(bool showMode READ showMode WRITE setShowMode NOTIFY showModeChanged FINAL)
    // Intervalo mínimo entre dos GO aceptados (0: sin protección).
    Q_PROPERTY(int goGuardMs READ goGuardMs WRITE setGoGuardMs NOTIFY goGuardMsChanged FINAL)

public:
    ControlCommands(AudioEngine* engine, PresetManager* presets, CueList* cues, FlowManager* flows,
                    UndoManager* undo, QObject* parent = nullptr);

    [[nodiscard]] int selectedChannel() const;
    [[nodiscard]] UndoManager* undoManager() const;
    [[nodiscard]] bool showMode() const;
    void setShowMode(bool on);
    [[nodiscard]] int goGuardMs() const;
    void setGoGuardMs(int ms);

    // --- Transporte (no entra en el historial) ---
    Q_INVOKABLE bool play(int channel);
    Q_INVOKABLE bool pause(int channel);
    Q_INVOKABLE bool stop(int channel);
    Q_INVOKABLE bool togglePlay(int channel);
    Q_INVOKABLE bool fadeIn(int channel);
    Q_INVOKABLE bool fadeOut(int channel);
    Q_INVOKABLE bool cancelFade(int channel);
    Q_INVOKABLE bool fade(int channel, double targetDb, double seconds, int curve = 0);
    Q_INVOKABLE bool setPlayhead(int channel, double seconds);
    Q_INVOKABLE bool stopAll();
    Q_INVOKABLE bool panic();

    // --- Niveles ---
    Q_INVOKABLE bool setVolume(int channel, double gain);
    Q_INVOKABLE bool setVolumeDb(int channel, double db);
    Q_INVOKABLE bool nudgeVolumeDb(int channel, double deltaDb);
    Q_INVOKABLE bool setPan(int channel, double pan);
    Q_INVOKABLE bool setMasterVolume(double gain);
    Q_INVOKABLE bool setMasterVolumeDb(double db);

    // --- Mute, solo, PFL y medidores ---
    Q_INVOKABLE bool mute(int channel, bool on);
    Q_INVOKABLE bool toggleMute(int channel);
    Q_INVOKABLE bool solo(int channel, bool on);
    Q_INVOKABLE bool toggleSolo(int channel);
    Q_INVOKABLE bool clearSolo();
    Q_INVOKABLE bool pfl(int channel, bool on);
    Q_INVOKABLE bool togglePfl(int channel);
    // channel = −1: el del master.
    Q_INVOKABLE bool resetClip(int channel);

    // --- Selección ---
    Q_INVOKABLE bool selectChannel(int channel);
    // Siguiente / anterior en el orden en que se muestran los canales.
    Q_INVOKABLE bool selectNextChannel();
    Q_INVOKABLE bool selectPreviousChannel();

    // --- Presets ---
    Q_INVOKABLE bool selectPreset(int index);
    Q_INVOKABLE bool renamePreset(int index, const QString& name);
    Q_INVOKABLE bool setPresetColor(int index, const QColor& color);
    Q_INVOKABLE bool resetPresetColor(int index);
    Q_INVOKABLE bool setPresetCrossfade(double seconds);
    // Ley de panorama del proyecto (0 potencia constante, 1 balance de la 1.0).
    Q_INVOKABLE bool setPanLaw(int law);

    // --- Cues ---
    Q_INVOKABLE bool go();
    Q_INVOKABLE bool back();
    Q_INVOKABLE bool cancelCues();
    Q_INVOKABLE bool setCueStandby(int index);
    // Ensayo: empieza desde un cue con el estado que habría en ese punto.
    Q_INVOKABLE bool rehearseFrom(int index);
    Q_INVOKABLE QString addCue(const QVariantMap& data, int index = -1);
    Q_INVOKABLE bool updateCue(const QString& id, const QVariantMap& data);
    Q_INVOKABLE bool removeCue(const QString& id);
    Q_INVOKABLE bool moveCue(int from, int to);

    // --- Flows ---
    Q_INVOKABLE bool runFlow(const QString& id);
    Q_INVOKABLE bool stopFlow();
    Q_INVOKABLE QString createFlow();
    Q_INVOKABLE bool updateFlow(const QString& id, const QVariantMap& data);
    Q_INVOKABLE bool renameFlow(const QString& id, const QString& name);
    Q_INVOKABLE bool removeFlow(const QString& id);

    // --- Configuración del canal (entra en el historial) ---
    Q_INVOKABLE bool setChannelName(int channel, const QString& name);
    Q_INVOKABLE bool setChannelColor(int channel, const QColor& color);
    Q_INVOKABLE bool resetChannelColor(int channel);
    Q_INVOKABLE bool setLoop(int channel, bool loop);
    Q_INVOKABLE bool setAux(int channel, bool aux);
    // Bus de salida del canal (0 MAIN, 1 AUX, 2… salidas extra).
    Q_INVOKABLE bool setOutput(int channel, int output);
    Q_INVOKABLE bool setFadeSeconds(int channel, int seconds);
    Q_INVOKABLE bool setFadeMode(int channel, int mode);
    Q_INVOKABLE bool setFadeMax(int channel, double gain);
    Q_INVOKABLE bool setFadeMin(int channel, double gain);
    // Parámetro de efecto por nombre de propiedad de ChannelEffects
    // (reverbMix, eqEnabled…).
    Q_INVOKABLE bool setEffect(int channel, const QString& property, const QVariant& value);
    Q_INVOKABLE bool setEqBand(int channel, int band, double gainDb);
    Q_INVOKABLE bool setChainOrder(int channel, const QStringList& order);
    // which: reverb | pitch | speed | eq
    Q_INVOKABLE bool resetEffect(int channel, const QString& which);
    Q_INVOKABLE bool setRegionStart(int channel, double fraction);
    Q_INVOKABLE bool setRegionEnd(int channel, double fraction);
    Q_INVOKABLE bool clearRegionStart(int channel);
    Q_INVOKABLE bool clearRegionEnd(int channel);
    Q_INVOKABLE bool resetRegion(int channel);
    Q_INVOKABLE bool setRegionEnabled(int channel, bool enabled);

    // --- Pistas ---
    Q_INVOKABLE bool bindTrack(int channel, const QString& filePath);
    Q_INVOKABLE bool bindTrackUrl(int channel, const QUrl& url);
    Q_INVOKABLE bool unbindChannel(int channel);
    Q_INVOKABLE bool setNormalize(const QString& filePath, bool normalize);
    Q_INVOKABLE bool setTrackTags(const QString& filePath, const QStringList& tags);
    // Preescucha por la salida de PFL (no entra en el historial).
    Q_INVOKABLE bool previewTrack(const QString& filePath);
    Q_INVOKABLE bool stopPreview();
    // No se pueden deshacer: quitan la pista de todos los presets o borran el archivo.
    Q_INVOKABLE bool unbindTrackEverywhere(const QString& filePath);
    Q_INVOKABLE bool importTrackUrl(const QUrl& url);
    Q_INVOKABLE bool removeTrack(const QString& filePath);

    // --- Disposición ---
    Q_INVOKABLE bool setChannelOrder(const QVariantList& order);
    Q_INVOKABLE bool setChannelCount(int count);
    Q_INVOKABLE bool setGridMode(bool grid);

    // --- Historial ---
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();

    // Ejecuta una acción por nombre (mesa física, OSC, pruebas). Los argumentos
    // se convierten a los tipos del método; false si no existe o no encaja.
    Q_INVOKABLE bool execute(const QString& name, const QVariantList& args = {});

signals:
    void selectedChannelChanged();
    // Tras cada acción aceptada, con su nombre (registro, pruebas, mesa).
    void commandExecuted(const QString& name);
    void showModeChanged();
    void goGuardMsChanged();
    // Acción de edición rechazada por estar en modo función.
    void rejectedInShowMode(const QString& name);
    // GO ignorado por llegar antes del intervalo mínimo.
    void goIgnored();

private:
    [[nodiscard]] AudioChannel* channel(int id) const;
    bool done(const char* name);
    // true (y avisa) si la acción está bloqueada por el modo función.
    bool locked(const char* name);
    bool changeChannel(int id, const char* property, const QVariant& value, const QString& text,
                       const char* name, bool merge = false);
    bool changeEffects(int id, const QString& text, const QString& mergeKey, const char* name,
                       const std::function<void(AudioChannel*)>& change);
    bool changeRegion(int id, const QString& text, const char* name,
                      const std::function<void(AudioChannel*)>& change);
    bool changeFlows(const QString& text, const char* name, const std::function<bool()>& change);
    bool changeCues(const QString& text, const char* name, const std::function<bool()>& change);

    AudioEngine* m_engine;
    MasterBus* m_master;
    TrackLibrary* m_library;
    PresetManager* m_presets;
    CueList* m_cues;
    FlowManager* m_flows;
    UndoManager* m_undo;
    int m_selected { -1 };
    bool m_showMode { false };
    int m_goGuardMs { 0 };
    QElapsedTimer m_lastGo;
};
