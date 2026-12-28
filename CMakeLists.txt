# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025 Luma Contributors

cmake_minimum_required(VERSION 3.21)

project(Luma
    VERSION 2.0.0
    DESCRIPTION "Mezclador de audio multipista para Linux"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# --- Dependencias ---
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network SerialPort)
qt_standard_project_setup(REQUIRES 6.8)

# Los .qml del módulo viven en varios subdirectorios (qml/, components/,
# style/). QTP0004=NEW hace que qt_add_qml_module genere un qmldir por
# subdirectorio, de modo que los tipos sean resolubles entre sí.
qt_policy(SET QTP0004 NEW)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PORTAUDIO  REQUIRED IMPORTED_TARGET GLOBAL portaudio-2.0)
pkg_check_modules(SNDFILE    REQUIRED IMPORTED_TARGET GLOBAL sndfile)
pkg_check_modules(MPG123     REQUIRED IMPORTED_TARGET GLOBAL libmpg123)
pkg_check_modules(SOUNDTOUCH REQUIRED IMPORTED_TARGET GLOBAL soundtouch)
pkg_check_modules(SOXR       REQUIRED IMPORTED_TARGET GLOBAL soxr)
# Entrada MIDI por el secuenciador ALSA (opcional: sin ella Luma se compila sin
# MIDI y lo indica en Preferencias). alsa-lib-devel / libasound2-dev / alsa-lib.
pkg_check_modules(ALSA IMPORTED_TARGET GLOBAL alsa)
if(NOT ALSA_FOUND)
    message(WARNING "ALSA (alsa-lib) not found: Luma will be built without MIDI input.")
endif()

# --- Biblioteca del motor/negocio (reutilizada por app y tests) ---
add_library(mixer_engine STATIC
    src/engine/interfaces/IAudioBackend.cpp
    src/engine/AppSettings.cpp
    src/engine/AudioDeviceManager.cpp
    src/engine/AudioEngine.cpp
    src/engine/AudioChannel.cpp
    src/engine/ChannelEffects.cpp
    src/engine/TrackTimeline.cpp
    src/engine/TrackLibrary.cpp
    src/engine/MasterBus.cpp
    src/engine/PresetManager.cpp
    src/engine/ProjectManager.cpp
    src/engine/SessionManager.cpp
    src/engine/ProjectPackage.cpp
    src/engine/flows/FlowManager.cpp
    src/engine/flows/FlowNodeConfig.cpp
    src/engine/flows/FlowPlayer.cpp
    src/engine/cues/CueList.cpp
    src/engine/cues/CueSheet.cpp
    src/engine/UndoManager.cpp
    src/engine/control/ControlCommands.cpp
    src/engine/control/ExternalControl.cpp
    src/engine/control/MidiInput.cpp
    src/engine/control/OscCodec.cpp
    src/engine/control/ControlSurfaceManager.cpp
    src/engine/control/SerialSurface.cpp
    src/engine/control/SurfaceFeedback.cpp
    src/engine/control/SurfaceProtocol.cpp
    src/engine/control/SurfaceTransport.h
    src/engine/backend/AudioFileDecoder.cpp
    src/engine/backend/DecodeService.cpp
    src/engine/backend/PortAudioBackend.cpp
    src/engine/dsp/Reverb.cpp
    src/engine/dsp/Eq.cpp
    src/engine/dsp/Limiter.cpp
    src/engine/dsp/Loudness.cpp
    src/engine/dsp/VoiceEffects.cpp
)
set_target_properties(mixer_engine PROPERTIES AUTOMOC ON)
target_include_directories(mixer_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/engine)
target_link_libraries(mixer_engine
    PUBLIC  Qt6::Core Qt6::Gui Qt6::Qml Qt6::Network Qt6::SerialPort
    PRIVATE PkgConfig::PORTAUDIO PkgConfig::SNDFILE PkgConfig::MPG123 PkgConfig::SOUNDTOUCH
            PkgConfig::SOXR
)
target_compile_options(mixer_engine PRIVATE -Wall -Wextra -Wpedantic)
if(ALSA_FOUND)
    target_link_libraries(mixer_engine PRIVATE PkgConfig::ALSA)
    target_compile_definitions(mixer_engine PRIVATE LUMA_HAVE_ALSA)
endif()
# Metatipos del motor: los usa el registro declarativo de QML de la app
# (src/QmlTypes.h, QML_FOREIGN).
qt_extract_metatypes(mixer_engine)

# --- Interfaz (módulo QML "Luma") ---
# Biblioteca estática con su plugin: la usan la aplicación y las pruebas QML.
# Contiene los singletons del motor (QmlTypes.h), los elementos con pintado
# propio (medidores, fader, forma de onda) y toda la interfaz de src/qml2.
file(GLOB_RECURSE LUMA_QML_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    CONFIGURE_DEPENDS src/qml2/*.qml)
# Singletons QML (pragma Singleton): deben marcarse antes de qt_add_qml_module.
set_source_files_properties(src/qml2/style/Theme.qml src/qml2/style/Icons.qml
    src/qml2/style/FadeModes.qml src/qml2/style/Fmt.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_library(luma_qml STATIC)
qt_add_qml_module(luma_qml
    URI Luma
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Luma
    DEPENDENCIES QtQuick
    SOURCES
        src/QmlTypes.h
        src/engine/ui/DbScale.h src/engine/ui/DbScale.cpp
        src/engine/ui/MeterItem.h src/engine/ui/MeterItem.cpp
        src/engine/ui/FaderItem.h src/engine/ui/FaderItem.cpp
        src/engine/ui/WaveformItem.h src/engine/ui/WaveformItem.cpp
    QML_FILES ${LUMA_QML_FILES}
)
target_include_directories(luma_qml PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/ui)
target_link_libraries(luma_qml PUBLIC mixer_engine Qt6::Quick Qt6::QuickControls2)
target_compile_options(luma_qml PRIVATE -Wall -Wextra -Wpedantic)

# Tipografías de la interfaz (Inter y JetBrains Mono, licencia OFL, subconjunto
# latino) en :/fonts; main.cpp las registra antes de cargar la interfaz.
qt_add_resources(luma_qml "luma_fonts"
    PREFIX "/fonts"
    BASE   "assets/fonts"
    FILES
        assets/fonts/inter-400.ttf
        assets/fonts/inter-500.ttf
        assets/fonts/inter-600.ttf
        assets/fonts/inter-700.ttf
        assets/fonts/inter-800.ttf
        assets/fonts/jetbrains-mono-500.ttf
        assets/fonts/jetbrains-mono-700.ttf
)
qt_add_resources(luma_qml "luma_images"
    PREFIX "/icons"
    BASE   "assets/icons"
    FILES  assets/icons/luma_128.png
)

# --- Aplicación ---
qt_add_executable(luma src/main.cpp)
target_compile_definitions(luma PRIVATE LUMA_VERSION="${PROJECT_VERSION}")
target_link_libraries(luma PRIVATE
    luma_qmlplugin mixer_engine Qt6::Gui Qt6::Quick Qt6::QuickControls2)
target_include_directories(luma PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# --- Traducciones (.po → .qm, embebidas en :/i18n) ---
# Fuente de traducción: ficheros gettext .po en translations/ (aptos para Flathub/
# Weblate). Se compilan a .qm con las herramientas de Qt Linguist si están
# disponibles (qt6-linguist en Fedora, qt6-l10n-tools en Debian/Ubuntu,
# qt6-tools en Arch). Cada distro las instala en una ruta distinta y fuera del
# PATH, así que se buscan en el directorio de binarios que declara el propio Qt.
find_program(LUMA_LCONVERT
    NAMES lconvert-qt6 lconvert
    HINTS ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS} ${QT6_INSTALL_PREFIX}/bin /usr/bin)
find_program(LUMA_LRELEASE
    NAMES lrelease-qt6 lrelease
    HINTS ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS} ${QT6_INSTALL_PREFIX}/bin /usr/bin)
if(LUMA_LCONVERT AND LUMA_LRELEASE)
    set(LUMA_LANGUAGES es fr de it pt nl)
    set(LUMA_QM_FILES "")
    foreach(lang IN LISTS LUMA_LANGUAGES)
        set(po_file ${CMAKE_CURRENT_SOURCE_DIR}/translations/luma_${lang}.po)
        if(EXISTS ${po_file})
            set(ts_file ${CMAKE_CURRENT_BINARY_DIR}/luma_${lang}.ts)
            set(qm_file ${CMAKE_CURRENT_BINARY_DIR}/luma_${lang}.qm)
            add_custom_command(
                OUTPUT ${qm_file}
                COMMAND ${LUMA_LCONVERT} ${po_file} -o ${ts_file}
                COMMAND ${LUMA_LRELEASE} ${ts_file} -qm ${qm_file}
                DEPENDS ${po_file}
                COMMENT "Compiling translation ${lang}"
                VERBATIM)
            list(APPEND LUMA_QM_FILES ${qm_file})
        endif()
    endforeach()
    if(LUMA_QM_FILES)
        qt_add_resources(luma "translations"
            PREFIX "/i18n"
            BASE   ${CMAKE_CURRENT_BINARY_DIR}
            FILES  ${LUMA_QM_FILES})
    endif()
else()
    message(WARNING
        "Qt Linguist tools (lconvert/lrelease) not found: Luma will be built "
        "English-only. Install qt6-linguist (Fedora), qt6-l10n-tools "
        "(Debian/Ubuntu) or qt6-tools (Arch) to embed the translations.")
endif()

# --- Instalación (jerarquía FHS; base del empaquetado AppImage, Fase 4) ---
include(GNUInstallDirs)

install(TARGETS luma
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Entrada de escritorio, icono y metadatos AppStream nombrados con el App ID
# (requisito de Flathub). El basename del .desktop debe coincidir con el App ID.
install(FILES packaging/io.github.dprietob.luma.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
foreach(icon_size 64 128 256 512)
    install(FILES assets/icons/luma_${icon_size}.png
        RENAME io.github.dprietob.luma.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps)
endforeach()
install(FILES packaging/io.github.dprietob.luma.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)

# Tipo MIME del proyecto (.luma) para asociar el fichero a la aplicación.
install(FILES packaging/io.github.dprietob.luma.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)

# --- Tests ---
option(LUMA_BUILD_SIMULATOR "Build the control surface simulator (tools/luma-console-sim)" ON)
if(LUMA_BUILD_SIMULATOR)
    add_subdirectory(tools/luma-console-sim)
endif()

option(LUMA_BUILD_TESTS "Build the unit tests" ON)
if(LUMA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# --- Empaquetado (.deb / .rpm) ---
include(cmake/Packaging.cmake)
