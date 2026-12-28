// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Registro declarativo de los objetos del motor en el módulo QML "Luma".
// Sustituye a setContextProperty(): la interfaz los usa como singletons
// tipados (AudioEngine.channelCount, ControlCommands.play(0)…), lo que permite
// que qmllint y el compilador de QML conozcan sus propiedades.
//
// Los objetos los crea main.cpp; cada singleton devuelve la instancia que se
// le asigna antes de cargar la interfaz. La biblioteca del motor no depende
// de este archivo (patrón QML_FOREIGN de Qt para instancias existentes).

#include "AppSettings.h"
#include "AudioChannel.h"
#include "AudioDeviceManager.h"
#include "AudioEngine.h"
#include "ChannelEffects.h"
#include "MasterBus.h"
#include "PresetManager.h"
#include "ProjectManager.h"
#include "SessionManager.h"
#include "TrackLibrary.h"
#include "TrackTimeline.h"
#include "UndoManager.h"
#include "control/ControlCommands.h"
#include "control/ControlSurfaceManager.h"
#include "control/ExternalControl.h"
#include "cues/CueList.h"
#include "flows/FlowManager.h"
#include "flows/FlowNodeConfig.h"

#include <QJSEngine>
#include <QQmlEngine>

namespace qmltypes {

// La instancia es de C++: QML no debe borrarla al destruir el motor de QML.
template <typename T> T* hand(T* instance, QJSEngine* engine)
{
    Q_ASSERT_X(instance, "QmlTypes", "singleton instance not set before loading QML");
    QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
    Q_UNUSED(engine)
    return instance;
}

} // namespace qmltypes

// Una estructura por singleton: moc no expande macros propias con Q_GADGET.

struct AudioEngineForeign
{
    Q_GADGET
    QML_FOREIGN(AudioEngine)
    QML_SINGLETON
    QML_NAMED_ELEMENT(AudioEngine)
public:
    inline static AudioEngine* s_instance = nullptr;
    static AudioEngine* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct MasterBusForeign
{
    Q_GADGET
    QML_FOREIGN(MasterBus)
    QML_SINGLETON
    QML_NAMED_ELEMENT(MasterBus)
public:
    inline static MasterBus* s_instance = nullptr;
    static MasterBus* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct TrackLibraryForeign
{
    Q_GADGET
    QML_FOREIGN(TrackLibrary)
    QML_SINGLETON
    QML_NAMED_ELEMENT(TrackLibrary)
public:
    inline static TrackLibrary* s_instance = nullptr;
    static TrackLibrary* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct PresetManagerForeign
{
    Q_GADGET
    QML_FOREIGN(PresetManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(PresetManager)
public:
    inline static PresetManager* s_instance = nullptr;
    static PresetManager* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct FlowManagerForeign
{
    Q_GADGET
    QML_FOREIGN(FlowManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(FlowManager)
public:
    inline static FlowManager* s_instance = nullptr;
    static FlowManager* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct FlowNodeConfigForeign
{
    Q_GADGET
    QML_FOREIGN(FlowNodeConfig)
    QML_SINGLETON
    QML_NAMED_ELEMENT(FlowNodeConfig)
public:
    inline static FlowNodeConfig* s_instance = nullptr;
    static FlowNodeConfig* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct ProjectManagerForeign
{
    Q_GADGET
    QML_FOREIGN(ProjectManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(ProjectManager)
public:
    inline static ProjectManager* s_instance = nullptr;
    static ProjectManager* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct SessionManagerForeign
{
    Q_GADGET
    QML_FOREIGN(SessionManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(SessionManager)
public:
    inline static SessionManager* s_instance = nullptr;
    static SessionManager* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct AppSettingsForeign
{
    Q_GADGET
    QML_FOREIGN(AppSettings)
    QML_SINGLETON
    QML_NAMED_ELEMENT(AppSettings)
public:
    inline static AppSettings* s_instance = nullptr;
    static AppSettings* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct AudioDeviceManagerForeign
{
    Q_GADGET
    QML_FOREIGN(AudioDeviceManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(AudioDevices)
public:
    inline static AudioDeviceManager* s_instance = nullptr;
    static AudioDeviceManager* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct CueListForeign
{
    Q_GADGET
    QML_FOREIGN(CueList)
    QML_SINGLETON
    QML_NAMED_ELEMENT(CueList)
public:
    inline static CueList* s_instance = nullptr;
    static CueList* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct ControlCommandsForeign
{
    Q_GADGET
    QML_FOREIGN(ControlCommands)
    QML_SINGLETON
    QML_NAMED_ELEMENT(ControlCommands)
public:
    inline static ControlCommands* s_instance = nullptr;
    static ControlCommands* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct UndoManagerForeign
{
    Q_GADGET
    QML_FOREIGN(UndoManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(UndoManager)
public:
    inline static UndoManager* s_instance = nullptr;
    static UndoManager* create(QQmlEngine*, QJSEngine* e) { return qmltypes::hand(s_instance, e); }
};

struct ExternalControlForeign
{
    Q_GADGET
    QML_FOREIGN(ExternalControl)
    QML_SINGLETON
    QML_NAMED_ELEMENT(ExternalControl)
public:
    inline static ExternalControl* s_instance = nullptr;
    static ExternalControl* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

struct ControlSurfaceForeign
{
    Q_GADGET
    QML_FOREIGN(ControlSurfaceManager)
    QML_SINGLETON
    QML_NAMED_ELEMENT(ControlSurface)
public:
    inline static ControlSurfaceManager* s_instance = nullptr;
    static ControlSurfaceManager* create(QQmlEngine*, QJSEngine* e)
    {
        return qmltypes::hand(s_instance, e);
    }
};

// Tipos que solo se obtienen a través de los singletons.

struct AudioChannelForeign
{
    Q_GADGET
    QML_FOREIGN(AudioChannel)
    QML_NAMED_ELEMENT(AudioChannel)
    QML_UNCREATABLE("AudioChannel comes from AudioEngine.channels")
};

struct ChannelEffectsForeign
{
    Q_GADGET
    QML_FOREIGN(ChannelEffects)
    QML_NAMED_ELEMENT(ChannelEffects)
    QML_UNCREATABLE("ChannelEffects comes from AudioChannel.effects")
};

struct TrackTimelineForeign
{
    Q_GADGET
    QML_FOREIGN(TrackTimeline)
    QML_NAMED_ELEMENT(TrackTimeline)
    QML_UNCREATABLE("TrackTimeline comes from AudioChannel.timeline")
};
