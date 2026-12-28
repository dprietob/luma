// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "QmlTypes.h"
#include "engine/backend/PortAudioBackend.h"
#include "engine/control/SerialSurface.h"

#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTimer>
#include <QTranslator>
#include <QtQml>

#include <memory>

// Módulo QML "Luma" enlazado estáticamente (luma_qmlplugin).
Q_IMPORT_QML_PLUGIN(LumaPlugin)

namespace {
constexpr char k_QmlUri[] = "Luma";
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Luma"));
    QGuiApplication::setOrganizationName(QStringLiteral("Luma"));
    QGuiApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.dprietob.luma"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // Tipografías del sistema visual (Inter para texto, JetBrains Mono para cifras).
    for (const char* font : { "inter-400", "inter-500", "inter-600", "inter-700", "inter-800",
                              "jetbrains-mono-500", "jetbrains-mono-700" }) {
        if (QFontDatabase::addApplicationFont(
                QStringLiteral(":/fonts/%1.ttf").arg(QLatin1String(font))) < 0)
            qWarning("Luma: could not load font %s", font);
    }
    QFont uiFont(QStringLiteral("Inter"));
    uiFont.setPixelSize(13);
    uiFont.setHintingPreference(QFont::PreferNoHinting);
    QGuiApplication::setFont(uiFont);

    // --- Infraestructura (Motor de audio) ---
    auto appSettings = std::make_unique<AppSettings>();
    auto backend = std::make_unique<PortAudioBackend>();
    // Sistema de audio y bloque del equipo, antes de abrir la salida.
    backend->setHostApi(appSettings->audioSystem());
    backend->setBufferFrames(appSettings->bufferFrames());
    if (!backend->initialize()) {
        qWarning("Luma: audio backend failed to initialize; continuing (UI only).");
    }

    // --- Capa de negocio (DI por constructor) ---
    auto masterBus = std::make_unique<MasterBus>(backend.get());
    auto trackLibrary = std::make_unique<TrackLibrary>();
    auto audioEngine =
        std::make_unique<AudioEngine>(backend.get(), masterBus.get(), trackLibrary.get());
    auto presetManager = std::make_unique<PresetManager>(audioEngine.get(), masterBus.get());
    auto sessionManager = std::make_unique<SessionManager>(trackLibrary.get(), presetManager.get());
    auto audioDevices = std::make_unique<AudioDeviceManager>(backend.get());
    auto flowManager =
        std::make_unique<FlowManager>(audioEngine.get(), presetManager.get(), backend.get());
    auto flowNodeConfig = std::make_unique<FlowNodeConfig>(backend.get());
    auto projectManager = std::make_unique<ProjectManager>(sessionManager.get(), trackLibrary.get(),
                                                           appSettings.get());
    sessionManager->setAudioDeviceManager(audioDevices.get());
    audioDevices->setHostApi(appSettings->audioSystem());
    audioDevices->setBufferFrames(appSettings->bufferFrames());
    QObject::connect(audioDevices.get(), &AudioDeviceManager::hostApiChanged, &app,
                     [&]() { appSettings->setAudioSystem(audioDevices->hostApi()); });
    QObject::connect(audioDevices.get(), &AudioDeviceManager::bufferFramesChanged, &app,
                     [&]() { appSettings->setBufferFrames(audioDevices->bufferFrames()); });
    projectManager->setPresetManager(presetManager.get());
    sessionManager->setFlowManager(flowManager.get());
    auto undoManager = std::make_unique<UndoManager>();
    auto cueList =
        std::make_unique<CueList>(audioEngine.get(), presetManager.get(), flowManager.get());
    auto controlCommands =
        std::make_unique<ControlCommands>(audioEngine.get(), presetManager.get(), cueList.get(),
                                          flowManager.get(), undoManager.get());
    sessionManager->setCueList(cueList.get());
    QSettings externalSettings;
    auto externalControl =
        std::make_unique<ExternalControl>(controlCommands.get(), audioEngine.get(),
                                          presetManager.get(), cueList.get(), &externalSettings);
    sessionManager->setAudioEngine(audioEngine.get());
    // Mesa de control física (Raspberry Pi Pico por USB, o el simulador).
    auto surfaceTransport = std::make_unique<SerialSurface>();
    auto controlSurface = std::make_unique<ControlSurfaceManager>(
        surfaceTransport.get(), controlCommands.get(), audioEngine.get(), presetManager.get(),
        cueList.get(), &externalSettings);

    auto translator = std::make_unique<QTranslator>();
    const QString languagePref = appSettings->language();
    const QString localeName = (languagePref.isEmpty() || languagePref == QStringLiteral("system"))
                                   ? QLocale::system().name()
                                   : languagePref;
    if (translator->load(QStringLiteral("luma_%1").arg(localeName), QStringLiteral(":/i18n")) ||
        translator->load(QStringLiteral("luma_%1").arg(localeName.left(2)),
                         QStringLiteral(":/i18n"))) {
        QCoreApplication::installTranslator(translator.get());
    }

    backend->setPanLaw(appSettings->panLaw());
    QObject::connect(appSettings.get(), &AppSettings::panLawChanged, &app,
                     [&]() { backend->setPanLaw(appSettings->panLaw()); });

    backend->setDecodeCacheBytes(static_cast<qint64>(appSettings->audioCacheMB()) * 1024 * 1024);
    QObject::connect(appSettings.get(), &AppSettings::audioCacheMBChanged, &app, [&]() {
        backend->setDecodeCacheBytes(static_cast<qint64>(appSettings->audioCacheMB()) * 1024 *
                                     1024);
    });

    const QStringList args = QGuiApplication::arguments();
    const QString openArg = args.size() > 1 ? args.at(1) : QString();
    QString startupProject;
    if (!openArg.isEmpty() &&
        QFileInfo(openArg).suffix().compare(QStringLiteral("luma"), Qt::CaseInsensitive) == 0 &&
        QFileInfo::exists(openArg)) {
        startupProject = openArg;
    } else if (appSettings->openLastOnStartup()) {
        const QString last = appSettings->lastProject();
        if (!last.isEmpty() && QFileInfo::exists(last)) startupProject = last;
    }
    if (!startupProject.isEmpty()) projectManager->setLoading(true);

    QObject::connect(projectManager.get(), &ProjectManager::projectChanged, &app, [&]() {
        if (!projectManager->hasProject()) audioEngine->stopAll();
        undoManager->clear(); // el historial no cruza proyectos
        cueList->cancel();
    });

    // --- Objetos para QML: singletons declarados en QmlTypes.h ---
    AudioEngineForeign::s_instance = audioEngine.get();
    MasterBusForeign::s_instance = masterBus.get();
    TrackLibraryForeign::s_instance = trackLibrary.get();
    PresetManagerForeign::s_instance = presetManager.get();
    FlowManagerForeign::s_instance = flowManager.get();
    FlowNodeConfigForeign::s_instance = flowNodeConfig.get();
    ProjectManagerForeign::s_instance = projectManager.get();
    SessionManagerForeign::s_instance = sessionManager.get();
    AppSettingsForeign::s_instance = appSettings.get();
    AudioDeviceManagerForeign::s_instance = audioDevices.get();
    CueListForeign::s_instance = cueList.get();
    ControlCommandsForeign::s_instance = controlCommands.get();
    UndoManagerForeign::s_instance = undoManager.get();
    ExternalControlForeign::s_instance = externalControl.get();
    ControlSurfaceForeign::s_instance = controlSurface.get();
    externalControl->start();
    controlSurface->start();
    controlCommands->setGoGuardMs(appSettings->goGuardMs());
    QObject::connect(appSettings.get(), &AppSettings::goGuardMsChanged, controlCommands.get(),
                     [cmd = controlCommands.get(), settings = appSettings.get()]() {
                         cmd->setGoGuardMs(settings->goGuardMs());
                     });

    QQmlApplicationEngine engine;

    QObject::connect(&app, &QGuiApplication::aboutToQuit, [&]() {
        projectManager->save();
        backend->shutdown();
    });

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.loadFromModule(k_QmlUri, QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) return -1;

    // LUMA_FPS=1: imprime los fotogramas por segundo de la ventana (pruebas de
    // rendimiento de la interfaz con muchos canales).
    if (qEnvironmentVariableIntValue("LUMA_FPS") == 1) {
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) {
            auto frames = std::make_shared<int>(0);
            QObject::connect(window, &QQuickWindow::frameSwapped, window,
                             [frames]() { ++*frames; });
            auto* fpsTimer = new QTimer(window);
            QObject::connect(fpsTimer, &QTimer::timeout, window, [frames]() {
                qInfo("Luma: %d fps", *frames);
                *frames = 0;
            });
            fpsTimer->start(1000);
        }
    }

    if (!startupProject.isEmpty()) {
        ProjectManager* pm = projectManager.get();
        auto done = std::make_shared<bool>(false);
        auto open = [done, pm, startupProject]() {
            if (*done) return;
            *done = true;
            pm->openProject(startupProject);
        };
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) {
            auto conn = std::make_shared<QMetaObject::Connection>();
            *conn = QObject::connect(window, &QQuickWindow::frameSwapped, pm, [conn, open]() {
                QObject::disconnect(*conn);
                open();
            });
        }
        QTimer::singleShot(1000, pm, open);
    }

    return app.exec();
}
