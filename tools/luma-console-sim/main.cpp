// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// luma-console-sim: simulador de la mesa de control física de Luma.
// Dibuja la mesa (8 tiras con OLED, dial, LED, M/S/PFL, fader, PLAY/STOP y la
// sección general) y habla el protocolo serie 2 por un pseudoterminal. Con
// Luma en marcha y la mesa activada en Preferencias › Mesa de control (puerto
// automático), Luma lo encuentra solo.

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("luma-console-sim"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Luma — simulador de mesa"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("ConsoleSim", "Main");
    return QGuiApplication::exec();
}
