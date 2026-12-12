// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Lista de cues para trabajar en directo: cada cue es una acción (sonar,
// fundir, parar, cambiar de preset, lanzar un flow…) con una espera previa y
// un modo de continuación. GO dispara el cue en espera (standby) y avanza;
// BACK retrocede sin disparar.
//
//  * ContinueNone: el siguiente espera a otro GO.
//  * ContinueAuto: el siguiente se dispara en cuanto este empieza.
//  * ContinueFollow: el siguiente se dispara cuando este termina (fin del
//    fundido, de la pista o del flow).
//
// Las acciones de canal pueden afectar a varios canales a la vez (todos con el
// mismo tiempo y curva); el cue termina cuando terminan todos. «Parar todo»
// puede fundir a silencio en vez de cortar. Cada cue lleva notas libres (el pie
// del guion) y la lista se exporta como hoja de cues (CSV o PDF).
//
// Ensayo: rehearseFrom() empieza desde un cue reconstruyendo el estado que
// habría en ese punto (preset, canales sonando y sus niveles).

#include <QAbstractListModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantMap>

class AudioEngine;
class PresetManager;
class FlowManager;
class QTimer;

class CueList final : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    Q_PROPERTY(int standby READ standby WRITE setStandby NOTIFY standbyChanged FINAL)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged FINAL)

public:
    enum Action : int {
        ActionPlay = 0,
        ActionFadeIn,  // arranca (si no suena) desde silencio y sube a targetDb
        ActionFadeTo,  // funde a targetDb sin tocar el transporte
        ActionFadeOut, // funde a silencio y para
        ActionStop,
        ActionPause,
        ActionPreset,
        ActionFlow,
        ActionStopAll,
    };
    Q_ENUM(Action)

    enum Continue : int { ContinueNone = 0, ContinueAuto, ContinueFollow };
    Q_ENUM(Continue)

    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        ActionRole,
        ChannelRole,
        TargetDbRole,
        SecondsRole,
        CurveRole,
        PresetRole,
        FlowIdRole,
        PreWaitRole,
        ContinueRole,
        RunningRole,  // el cue está en marcha (espera previa o acción sin terminar)
        ChannelsRole, // canales efectivos (lista; uno o varios)
        NotesRole,
        FadeAllRole,  // «Parar todo» con fundido de `seconds`
        UseLevelRole, // «Reproducir» fija antes el nivel `targetDb`
    };
    Q_ENUM(Roles)

    struct Cue
    {
        QString id;
        QString name;
        int action { ActionPlay };
        int channel { 0 };
        double targetDb { 0.0 };
        double seconds { 2.0 };
        int curve { 0 };
        int preset { 0 };
        QString flowId;
        double preWait { 0.0 };
        int continueMode { ContinueNone };
        // Varios canales: si está vacía, solo `channel`. Si no, `channel` es el
        // primero (compatibilidad con proyectos y vistas de un solo canal).
        QList<int> channels;
        QString notes;
        bool fadeAll { false };
        // «Reproducir»: pone el canal a targetDb antes de sonar (y ahí se queda).
        bool useLevel { false };
    };

    // Resultado del último ensayo (para avisar en la interfaz).
    struct Rehearsal
    {
        int index { -1 };
        int sounding { 0 };     // canales que se han puesto a sonar
        int skippedFlows { 0 }; // flujos anteriores que no se reconstruyen
    };

    CueList(AudioEngine* engine, PresetManager* presets, FlowManager* flows,
            QObject* parent = nullptr);
    ~CueList() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;
    [[nodiscard]] int standby() const;
    void setStandby(int index);
    [[nodiscard]] bool active() const;

    [[nodiscard]] Cue cueAt(int index) const;
    [[nodiscard]] int indexOf(const QString& id) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap cueData(int index) const;
    // Canales a los que afecta un cue (al menos uno para acciones de canal).
    [[nodiscard]] static QList<int> channelsOf(const Cue& cue);
    [[nodiscard]] static bool isChannelAction(int action);

    // Hoja de cues para el regidor: número, nombre, acción, espera, después y
    // notas. Devuelven false si no se puede escribir el archivo.
    Q_INVOKABLE bool exportCsv(const QUrl& file) const;
    Q_INVOKABLE bool exportPdf(const QUrl& file, const QString& title) const;
    // Texto legible de la acción de un cue («Fade out · Lluvia, Viento · 3 s»).
    [[nodiscard]] Q_INVOKABLE QString describe(int index) const;

    // Edición. Las claves del mapa son los nombres de los roles.
    QString addCue(const QVariantMap& data, int index = -1);
    bool updateCue(const QString& id, const QVariantMap& data);
    bool removeCue(const QString& id);
    bool moveCue(int from, int to);

    // Directo.
    bool go();
    bool back();
    // Cancela esperas y continuaciones pendientes (no para el audio).
    void cancel();
    // Ensayo desde un cue: para todo, pone el preset y los canales que estarían
    // sonando (desde su inicio, con su nivel) y deja ese cue en espera.
    bool rehearseFrom(int index);
    [[nodiscard]] Rehearsal lastRehearsal() const;

    [[nodiscard]] QJsonArray toJson() const;
    void applyJson(const QJsonArray& cues);

signals:
    void countChanged();
    void standbyChanged();
    void activeChanged();
    void cueFired(int index);
    void cueFinished(int index);
    void cuesEdited(); // cualquier cambio de la lista (para deshacer y guardar)
    void rehearsalStarted(int index, int sounding, int skippedFlows);

private:
    void fire(int index);
    void execute(int index);
    void complete(int index);
    void continueAfter(int index, int mode);
    void setRunning(const QString& id, bool running);
    void updateActive();
    static void fromMap(Cue& cue, const QVariantMap& data);
    [[nodiscard]] static QVariantMap toMap(const Cue& cue);

    AudioEngine* m_engine;
    PresetManager* m_presets;
    FlowManager* m_flows;
    QList<Cue> m_cues;
    QSet<QString> m_running;
    QList<QTimer*> m_timers;
    QList<QMetaObject::Connection> m_watches;
    int m_standby { 0 };
    int m_generation { 0 };
    int m_nextId { 1 };
    bool m_active { false };
    Rehearsal m_rehearsal;
};
