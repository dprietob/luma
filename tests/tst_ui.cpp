// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Pruebas de la interfaz 2.0 (fase 4): componentes base y tira de canal sobre
// el motor real con un backend simulado (qmltests-ui/*.qml).

#include "MockAudioBackend.h"
#include "QmlTypes.h"

#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>

#include <QDir>
#include <QQmlContext>
#include <QQmlEngine>
#include <QTemporaryDir>

Q_IMPORT_QML_PLUGIN(LumaPlugin)

class UiSetup : public QObject
{
    Q_OBJECT

public slots:
    void applicationAvailable()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("LumaTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_ui"));
        m_dir = std::make_unique<QTemporaryDir>();
        m_backend = std::make_unique<MockAudioBackend>();
        m_master = std::make_unique<MasterBus>(m_backend.get());
        m_library = std::make_unique<TrackLibrary>();
        m_engine = std::make_unique<AudioEngine>(m_backend.get(), m_master.get(), m_library.get());
        m_presets = std::make_unique<PresetManager>(m_engine.get(), m_master.get());
        m_session = std::make_unique<SessionManager>(m_library.get(), m_presets.get());
        m_devices = std::make_unique<AudioDeviceManager>(m_backend.get());
        m_flows = std::make_unique<FlowManager>(m_engine.get(), m_presets.get(), m_backend.get());
        m_nodeConfig = std::make_unique<FlowNodeConfig>(m_backend.get());
        m_settings = std::make_unique<AppSettings>();
        m_projects =
            std::make_unique<ProjectManager>(m_session.get(), m_library.get(), m_settings.get());
        m_undo = std::make_unique<UndoManager>();
        m_cues = std::make_unique<CueList>(m_engine.get(), m_presets.get(), m_flows.get());
        m_commands = std::make_unique<ControlCommands>(m_engine.get(), m_presets.get(),
                                                       m_cues.get(), m_flows.get(), m_undo.get());

        AudioEngineForeign::s_instance = m_engine.get();
        MasterBusForeign::s_instance = m_master.get();
        TrackLibraryForeign::s_instance = m_library.get();
        PresetManagerForeign::s_instance = m_presets.get();
        FlowManagerForeign::s_instance = m_flows.get();
        FlowNodeConfigForeign::s_instance = m_nodeConfig.get();
        ProjectManagerForeign::s_instance = m_projects.get();
        SessionManagerForeign::s_instance = m_session.get();
        AppSettingsForeign::s_instance = m_settings.get();
        AudioDeviceManagerForeign::s_instance = m_devices.get();
        CueListForeign::s_instance = m_cues.get();
        ControlCommandsForeign::s_instance = m_commands.get();
        UndoManagerForeign::s_instance = m_undo.get();
    }

    void qmlEngineAvailable(QQmlEngine* engine)
    {
        // Pista de prueba (el backend simulado no decodifica: basta con que exista).
        const QString track = m_dir->filePath(QStringLiteral("prueba.wav"));
        QFile f(track);
        if (f.open(QIODevice::WriteOnly)) f.write("data");
        engine->rootContext()->setContextProperty(QStringLiteral("testTrack"), track);
    }

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<MockAudioBackend> m_backend;
    std::unique_ptr<MasterBus> m_master;
    std::unique_ptr<TrackLibrary> m_library;
    std::unique_ptr<AudioEngine> m_engine;
    std::unique_ptr<PresetManager> m_presets;
    std::unique_ptr<SessionManager> m_session;
    std::unique_ptr<AudioDeviceManager> m_devices;
    std::unique_ptr<FlowManager> m_flows;
    std::unique_ptr<FlowNodeConfig> m_nodeConfig;
    std::unique_ptr<AppSettings> m_settings;
    std::unique_ptr<ProjectManager> m_projects;
    std::unique_ptr<UndoManager> m_undo;
    std::unique_ptr<CueList> m_cues;
    std::unique_ptr<ControlCommands> m_commands;
};

QUICK_TEST_MAIN_WITH_SETUP(tst_ui, UiSetup)

#include "tst_ui.moc"
