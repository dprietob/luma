// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariantList>

class AppSettings final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int windowWidth READ windowWidth WRITE setWindowWidth NOTIFY windowWidthChanged FINAL)
    Q_PROPERTY(
        int windowHeight READ windowHeight WRITE setWindowHeight NOTIFY windowHeightChanged FINAL)
    Q_PROPERTY(bool windowMaximized READ windowMaximized WRITE setWindowMaximized NOTIFY
                   windowMaximizedChanged FINAL)
    Q_PROPERTY(int audioCacheMB READ audioCacheMB WRITE setAudioCacheMB NOTIFY audioCacheMBChanged
                   FINAL)
    // Ley de panorama: 0 = potencia constante (2.0), 1 = balance (Luma 1.0).
    Q_PROPERTY(int panLaw READ panLaw WRITE setPanLaw NOTIFY panLawChanged FINAL)
    // Intervalo mínimo entre dos GO (ms; 0 = sin protección).
    Q_PROPERTY(int goGuardMs READ goGuardMs WRITE setGoGuardMs NOTIFY goGuardMsChanged FINAL)
    // Sistema de audio (API de PortAudio; vacío = automático) y tamaño de bloque
    // (0 = por defecto). Son del equipo, no del proyecto.
    Q_PROPERTY(QString audioSystem READ audioSystem WRITE setAudioSystem NOTIFY audioSystemChanged FINAL)
    Q_PROPERTY(int bufferFrames READ bufferFrames WRITE setBufferFrames NOTIFY bufferFramesChanged FINAL)
    Q_PROPERTY(bool openLastOnStartup READ openLastOnStartup WRITE setOpenLastOnStartup NOTIFY
                   openLastOnStartupChanged FINAL)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged FINAL)
    // Interfaz: tema claro y ventana sin marco del sistema.
    Q_PROPERTY(bool lightTheme READ lightTheme WRITE setLightTheme NOTIFY lightThemeChanged FINAL)
    Q_PROPERTY(bool frameless READ frameless WRITE setFrameless NOTIFY framelessChanged FINAL)
    Q_PROPERTY(int shortcutsRevision READ shortcutsRevision NOTIFY shortcutsChanged FINAL)
    Q_PROPERTY(bool capturing READ capturing WRITE setCapturing NOTIFY capturingChanged FINAL)

public:
    explicit AppSettings(QObject* parent = nullptr);

    [[nodiscard]] int windowWidth() const;
    [[nodiscard]] int windowHeight() const;
    [[nodiscard]] bool windowMaximized() const;
    [[nodiscard]] int audioCacheMB() const;
    [[nodiscard]] int panLaw() const;
    void setPanLaw(int value);
    [[nodiscard]] int goGuardMs() const;
    void setGoGuardMs(int ms);
    [[nodiscard]] QString audioSystem() const;
    void setAudioSystem(const QString& system);
    [[nodiscard]] int bufferFrames() const;
    void setBufferFrames(int frames);
    [[nodiscard]] bool openLastOnStartup() const;
    [[nodiscard]] bool lightTheme() const;
    void setLightTheme(bool light);
    [[nodiscard]] bool frameless() const;
    void setFrameless(bool frameless);
    [[nodiscard]] QString language() const;
    [[nodiscard]] Q_INVOKABLE QVariantList availableLanguages() const;

    void setWindowWidth(int value);
    void setWindowHeight(int value);
    void setWindowMaximized(bool value);
    void setAudioCacheMB(int value);
    void setOpenLastOnStartup(bool value);
    void setLanguage(const QString& value);

    [[nodiscard]] QString lastProject() const;
    void setLastProject(const QString& path);

    [[nodiscard]] QStringList recentProjects() const;
    void setRecentProjects(const QStringList& paths);

    [[nodiscard]] int shortcutsRevision() const;
    [[nodiscard]] Q_INVOKABLE QString shortcut(const QString& id) const;
    [[nodiscard]] Q_INVOKABLE QString defaultShortcut(const QString& id) const;
    Q_INVOKABLE void setShortcut(const QString& id, const QString& sequence);
    Q_INVOKABLE void resetShortcut(const QString& id);
    [[nodiscard]] Q_INVOKABLE QVariantList shortcutList() const;
    [[nodiscard]] Q_INVOKABLE QString sequenceFromEvent(int key, int modifiers) const;

    [[nodiscard]] bool capturing() const;
    void setCapturing(bool value);

signals:
    void windowWidthChanged();
    void windowHeightChanged();
    void windowMaximizedChanged();
    void audioCacheMBChanged();
    void panLawChanged();
    void goGuardMsChanged();
    void audioSystemChanged();
    void bufferFramesChanged();
    void openLastOnStartupChanged();
    void lightThemeChanged();
    void framelessChanged();
    void languageChanged();
    void shortcutsChanged();
    void capturingChanged();

private:
    QSettings m_settings;
    int m_shortcutsRevision { 0 };
    bool m_capturing { false };
};
