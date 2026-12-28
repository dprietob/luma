# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025 Luma Contributors

find_package(Qt6 6.8 REQUIRED COMPONENTS Test)

function(add_mixer_test name)
    qt_add_executable(${name} ${name}.cpp MockAudioBackend.h)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE mixer_engine Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_mixer_test(tst_audiochannel)
add_mixer_test(tst_importflow)

# Test de integración del fader: arrastra el slider real y comprueba que el
# volumen del AudioChannel baja (reproduce el fallo reportado en la UI).
find_package(Qt6 6.8 REQUIRED COMPONENTS QuickTest Quick QuickControls2)
qt_add_executable(tst_fader_integration tst_fader_integration.cpp MockAudioBackend.h)
set_target_properties(tst_fader_integration PROPERTIES AUTOMOC ON)
target_include_directories(tst_fader_integration PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tst_fader_integration PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qmltests")
target_link_libraries(tst_fader_integration PRIVATE
    mixer_engine Qt6::QuickTest Qt6::Quick Qt6::QuickControls2 Qt6::Qml Qt6::Gui)
add_test(NAME tst_fader_integration COMMAND tst_fader_integration)
set_tests_properties(tst_fader_integration PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# tst_decoder y tst_mixer generan fixtures WAV con libsndfile.
add_mixer_test(tst_decoder)
target_link_libraries(tst_decoder PRIVATE PkgConfig::SNDFILE)
target_compile_definitions(tst_decoder PRIVATE FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

add_mixer_test(tst_mixer)
target_link_libraries(tst_mixer PRIVATE PkgConfig::SNDFILE)

# Persistencia de sesión JSON (Fase 4): ida y vuelta + casos límite.
add_mixer_test(tst_session)

# Presets/escenas: captura, restauración independiente y detención al cambiar.
add_mixer_test(tst_preset)

# Flujos (Fase 0): CRUD, round-trip JSON y persistencia en sesión.
add_mixer_test(tst_flow)

# Proyectos (.luma): creación de carpeta, copia de pistas, rutas relativas y recientes.
add_mixer_test(tst_project)

# Congelación de la interfaz (Fase 0 del plan 2.0): mide cuánto se bloquea el
# hilo principal al asignar una pista larga y al cambiar de preset.
add_mixer_test(tst_responsiveness)
target_sources(tst_responsiveness PRIVATE TestAudio.h)
target_link_libraries(tst_responsiveness PRIVATE PkgConfig::SNDFILE)
set_tests_properties(tst_responsiveness PROPERTIES TIMEOUT 300)

# Banco de pruebas del motor: renderiza N voces con efectos sin dispositivo de
# audio y mide el tiempo por bloque. Se ejecuta a mano o en la CI; aquí solo se
# registra una pasada corta para que siga compilando y funcionando.
qt_add_executable(bench_engine bench_engine.cpp TestAudio.h)
target_include_directories(bench_engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bench_engine PRIVATE mixer_engine PkgConfig::SNDFILE)
add_test(NAME bench_engine_smoke COMMAND bench_engine --voices 4 --seconds 1)

# Prueba de resistencia (fase 10): Luma entero sin interfaz durante horas, con
# la mesa manejada por un transporte en memoria. En ctest solo unos segundos.
qt_add_executable(soak_engine soak_engine.cpp TestAudio.h)
target_include_directories(soak_engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(soak_engine PRIVATE mixer_engine PkgConfig::SNDFILE)
add_test(NAME soak_engine_smoke
         COMMAND soak_engine --minutes 0.25 --audio-minutes 2 --presets 2 --channels 4
                 --preset-every 5 --report-every 5)

# Motor de tiempo real (Fase 1): fundidos del motor, suavizado, limitador,
# ley de panorama y liberación diferida de voces con el hilo de audio activo.
add_mixer_test(tst_engine_rt)
target_sources(tst_engine_rt PRIVATE TestAudio.h)
target_link_libraries(tst_engine_rt PRIVATE PkgConfig::SNDFILE)

# Lista de cues (fase 3): función completa con GO, continuaciones y persistencia.
add_mixer_test(tst_cues)

# Capa de comandos (fase 3): toda acción de la interfaz pasa por ControlCommands
# (análisis de los .qml + reproducción de cada acción) y el historial de deshacer.
add_mixer_test(tst_commands)
target_compile_definitions(tst_commands PRIVATE QML_SOURCE_DIR="${CMAKE_SOURCE_DIR}/src/qml2"
    COMMANDS_SOURCE="${CMAKE_SOURCE_DIR}/src/engine/control/ControlCommands.cpp")

# Control externo (fase 5): códec y direcciones OSC, socket UDP local con
# respuesta de estado, asignaciones MIDI, aprendizaje y recogida de faders.
add_mixer_test(tst_external)

# Paquete del proyecto (fase 8): exportar/importar .lumapkg con las pistas.
add_mixer_test(tst_package)

# Salidas (fase 8): buses en pares de canales, sistema de audio y proyecto.
add_mixer_test(tst_outputs)

# Mesa de control (fase 9): protocolo, gestor de superficies y publicador.
add_mixer_test(tst_surface)

# Migración (fase 10): proyectos guardados por Luma 1.0.0 (tests/fixtures/v1).
add_mixer_test(tst_migration)
target_compile_definitions(tst_migration PRIVATE FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

# Interfaz 2.0 (fase 4): componentes base y tira de canal (qmltests-ui).
qt_add_executable(tst_ui tst_ui.cpp MockAudioBackend.h)
set_target_properties(tst_ui PROPERTIES AUTOMOC ON)
target_include_directories(tst_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tst_ui PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qmltests-ui")
target_link_libraries(tst_ui PRIVATE
    luma_qmlplugin luma_qml mixer_engine Qt6::QuickTest Qt6::Quick Qt6::QuickControls2 Qt6::Qml Qt6::Gui)
add_test(NAME tst_ui COMMAND tst_ui)
set_tests_properties(tst_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
