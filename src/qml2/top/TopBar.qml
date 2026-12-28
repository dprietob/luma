import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window

// Cabecera (56 px): proyecto y guardado, presets, reloj y cronómetro del
// show, estado del audio, deshacer, preferencias y PÁNICO.
Rectangle {
    id: bar
    color: Theme.panel
    implicitHeight: 56

    property date now: new Date()
    property real showStart: 0 // ms; 0 = cronómetro parado
    signal preferencesRequested(int tab)
    signal projectsRequested
    signal saveRequested
    signal packageRequested
    signal showModeToggleRequested

    Timer {
        interval: 500
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: bar.now = new Date()
    }

    function anyPlaying() {
        for (let i = 0; i < AudioEngine.channelCount; ++i) {
            const ch = AudioEngine.channelAt(i);
            if (ch && ch.isPlaying)
                return true;
        }
        return false;
    }
    function requestPreset(index) {
        if (index === PresetManager.activePreset || FlowManager.running)
            return;
        if (bar.anyPlaying()) {
            presetDialog.target = index;
            presetDialog.open();
        } else {
            ControlCommands.selectPreset(index);
        }
    }

    // La barra arrastra la ventana cuando no hay decoración del sistema.
    MouseArea {
        anchors.fill: parent
        enabled: AppSettings.frameless
        onPressed: if (bar.Window.window)
            bar.Window.window.startSystemMove()
        onDoubleClicked: {
            const w = bar.Window.window;
            if (w)
                w.visibility === Window.Maximized ? w.showNormal() : w.showMaximized();
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.s4
        anchors.rightMargin: Theme.s3
        spacing: Theme.s3

        // Logo y proyecto
        LButton {
            variant: "tertiary"
            leftPadding: 4
            rightPadding: 8
            accessibleName: qsTr("Projects")
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Close the project and go to the start screen")
            onClicked: bar.projectsRequested()
            contentItem: Row {
                spacing: 8
                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: "qrc:/icons/luma_128.png"
                    width: 24
                    height: 24
                    sourceSize: Qt.size(48, 48)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Luma"
                    color: Theme.text
                    font.pixelSize: Theme.fontMid
                    font.weight: Font.ExtraBold
                }
            }
        }
        ColumnLayout {
            Layout.maximumWidth: 200
            spacing: 0
            Text {
                Layout.fillWidth: true
                text: ProjectManager.projectName
                color: Theme.text
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                // Guardado del archivo del proyecto; con cambios pendientes, la hora de
                // la última copia de seguridad automática (.autosave).
                text: {
                    if (ProjectManager.unsavedChanges) {
                        const backup = ProjectManager.lastBackup;
                        return backup && !isNaN(backup.getTime()) ? qsTr("Unsaved changes · backup %1").arg(Fmt.ago(backup, bar.now)) : qsTr("Unsaved changes");
                    }
                    const saved = ProjectManager.lastSaved;
                    return saved && !isNaN(saved.getTime()) ? qsTr("Saved · %1").arg(Fmt.ago(saved, bar.now)) : "";
                }
                color: ProjectManager.unsavedChanges ? Theme.pausedText : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }

        Rectangle {
            width: 1
            height: 28
            color: Theme.border
        }

        // Presets
        PresetSelector {
            onPresetRequested: index => bar.requestPreset(index)
        }

        Item {
            Layout.fillWidth: true
        }

        // Reloj y cronómetro
        ColumnLayout {
            spacing: 0
            Text {
                Layout.alignment: Qt.AlignRight
                text: Fmt.clock(bar.now)
                color: Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontMid
                font.weight: Font.Bold
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: bar.showStart > 0 ? qsTr("show %1").arg(Fmt.time((bar.now.getTime() - bar.showStart) / 1000, false)) : qsTr("show —")
                color: bar.showStart > 0 ? Theme.accentText : Theme.textSecondary
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontSmall
                TapHandler {
                    onTapped: bar.showStart = bar.showStart > 0 ? 0 : Date.now()
                }
                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
                ToolTip.visible: hoverTimer.hovered
                ToolTip.text: qsTr("Show timer: starts with the first GO; click to start or reset")
                HoverHandler {
                    id: hoverTimer
                }
            }
        }
        Connections {
            target: CueList
            function onActiveChanged() {
                if (CueList.active && bar.showStart === 0)
                    bar.showStart = Date.now();
            }
        }

        // Estado del audio
        LButton {
            variant: "secondary"
            // Mismo margen interior en vertical y en horizontal.
            padding: 6
            leftPadding: 6
            rightPadding: 6
            implicitHeight: implicitContentHeight + topPadding + bottomPadding
            accessibleName: qsTr("Audio status: %1").arg(AudioEngine.audioRunning ? AudioEngine.audioDevice : qsTr("stopped"))
            onClicked: bar.preferencesRequested(0)
            contentItem: Row {
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 8
                    radius: 4
                    color: !AudioEngine.audioRunning ? Theme.danger : (AudioEngine.glitches > 0 ? Theme.paused : Theme.playing)
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        text: AudioEngine.audioRunning ? (AudioEngine.audioDevice.length > 0 ? AudioEngine.audioDevice : qsTr("Audio on")) : qsTr("No audio")
                        color: Theme.text
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        width: Math.min(implicitWidth, 180)
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: AudioEngine.audioRunning
                        text: qsTr("%1 kHz · %2 ms · %n glitch(es)", "", AudioEngine.glitches).arg(Fmt.number(AudioEngine.sampleRate / 1000, 1)).arg(Fmt.number(AudioEngine.latencyMs, 1))
                        color: AudioEngine.glitches > 0 ? Theme.pausedText : Theme.textSecondary
                        font.family: Theme.monoFamily
                        font.pixelSize: 11
                    }
                }
            }
        }

        LButton {
            variant: "tertiary"
            iconPath: Icons.save
            enabled: ProjectManager.hasProject && !ProjectManager.recoveryAvailable
            fgOverride: ProjectManager.unsavedChanges && enabled ? Theme.accentText : "transparent"
            accessibleName: qsTr("Save project (%1)").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("saveProject")))
            onClicked: bar.saveRequested()
        }
        LButton {
            variant: "tertiary"
            iconPath: Icons.packageBox
            enabled: ProjectManager.hasProject && !ProjectManager.packaging && !ControlCommands.showMode
            accessibleName: qsTr("Package the project with its tracks…")
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Package the project and all its tracks into a single file, to take it to another computer")
            onClicked: bar.packageRequested()
        }
        Rectangle {
            implicitWidth: 1
            implicitHeight: 24
            color: Theme.border
        }
        LButton {
            variant: "tertiary"
            iconPath: Icons.undo
            enabled: UndoManager.canUndo && !ControlCommands.showMode
            accessibleName: UndoManager.canUndo ? qsTr("Undo %1").arg(UndoManager.undoText) : qsTr("Undo")
            ToolTip.visible: hovered
            ToolTip.text: accessibleName
            onClicked: ControlCommands.execute("undo")
        }
        LButton {
            variant: "tertiary"
            iconPath: Icons.redo
            enabled: UndoManager.canRedo && !ControlCommands.showMode
            accessibleName: UndoManager.canRedo ? qsTr("Redo %1").arg(UndoManager.redoText) : qsTr("Redo")
            ToolTip.visible: hovered
            ToolTip.text: accessibleName
            onClicked: ControlCommands.execute("redo")
        }
        LButton {
            variant: "tertiary"
            iconPath: Icons.gear
            accessibleName: qsTr("Preferences")
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Preferences")
            onClicked: bar.preferencesRequested(1)
        }

        // Modo función: bloquea la edición durante la función.
        LButton {
            variant: ControlCommands.showMode ? "primary" : "tertiary"
            iconPath: ControlCommands.showMode ? Icons.lock : Icons.unlock
            text: ControlCommands.showMode ? qsTr("Show mode") : ""
            accessibleName: ControlCommands.showMode ? qsTr("Leave show mode (%1)").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("showMode"))) : qsTr("Show mode: lock editing (%1)").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("showMode")))
            ToolTip.visible: hovered
            ToolTip.delay: 500
            ToolTip.text: accessibleName
            onClicked: bar.showModeToggleRequested()
        }

        PanicButton {}

        WindowButtons {
            visible: AppSettings.frameless
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        // En modo función, una línea de acento en toda la cabecera.
        height: ControlCommands.showMode ? 2 : 1
        color: ControlCommands.showMode ? Theme.accent : Theme.border
    }

    LDialog {
        id: presetDialog
        property int target: 0
        title: qsTr("Change to %1?").arg(PresetManager.presetName(target) || qsTr("P%1").arg(target + 1))
        message: qsTr("Channels are playing. Those that change track fade out over %1 s; the rest glide to their new level.").arg(Fmt.number(PresetManager.crossfadeSeconds, 1))
        acceptText: qsTr("Change preset")
        onAccepted: ControlCommands.selectPreset(target)
    }
}
