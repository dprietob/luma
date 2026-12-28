# SPDX-License-Identifier: GPL-3.0-or-later
# Simulador de la mesa de control (fase 9): no se instala.

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2)

qt_add_executable(luma-console-sim
    main.cpp
    PtyConsole.cpp
    PtyConsole.h
    ${CMAKE_SOURCE_DIR}/src/engine/control/SurfaceProtocol.cpp)

qt_add_qml_module(luma-console-sim
    URI ConsoleSim
    VERSION 1.0
    QML_FILES Main.qml Strip.qml Oled.qml Knob.qml Fader.qml HwButton.qml
    NO_RESOURCE_TARGET_PATH)

target_include_directories(luma-console-sim PRIVATE ${CMAKE_SOURCE_DIR}/src/engine)
target_link_libraries(luma-console-sim PRIVATE Qt6::Quick Qt6::QuickControls2)
