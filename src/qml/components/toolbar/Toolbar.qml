import QtQuick
import QtQuick.Layouts
import QtQuick.Window

Rectangle {
    id: toolbar
    color: Theme.bgBase

    property bool reorderMode: false

    MouseArea {
        anchors.fill: parent
        onPressed: if (Window.window)
            Window.window.startSystemMove()
    }

    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("masterMin"))
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.setMasterVolume(0)
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("panic"))
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.panic()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("undo"))
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.undo()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("redo"))
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.redo()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("go"))
        enabled: !AppSettings.capturing && CueList.count > 0
        onActivated: ControlCommands.go()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("back"))
        enabled: !AppSettings.capturing && CueList.count > 0
        onActivated: ControlCommands.back()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingL
        anchors.rightMargin: Theme.spacingL
        spacing: Theme.spacingL

        Text {
            text: "LUMA"
            color: Theme.accent
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeLarge
            font.bold: true
        }

        CButton {
            symbol: qsTr("PROJECTS")
            fontSmall: true
            Accessible.name: qsTr("Close project and go to the welcome screen")
            onClicked: ProjectManager.closeProject()
        }

        Text {
            text: ProjectManager.projectName
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideRight
            Layout.maximumWidth: 160
        }

        Text {
            text: qsTr("MASTER")
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
        }

        HFader {
            size: 450
            value: MasterBus.channelMasterVolume
            vuLeft: MasterBus.masterVuLeft
            vuRight: MasterBus.masterVuRight
            onMoved: value => ControlCommands.setMasterVolume(value)
        }

        // Master: nivel en dB, pico retenido (rojo si el limitador ha tenido
        // que actuar; clic para borrarlo) y sonoridad a corto plazo.
        ColumnLayout {
            spacing: 0
            Text {
                text: MasterBus.channelMasterVolume > 0
                      ? qsTr("%1 dB").arg(MasterBus.channelMasterVolumeDb.toFixed(1)) : "−∞ dB"
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
            }
            Text {
                text: qsTr("pk %1").arg(MasterBus.peakHoldDb > -90 ? MasterBus.peakHoldDb.toFixed(1) : "—")
                color: MasterBus.clipped ? Theme.trackError : Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
                TapHandler {
                    onTapped: ControlCommands.resetClip(-1)
                }
            }
            Text {
                text: MasterBus.shortTermLufs > -69 ? qsTr("%1 LUFS").arg(MasterBus.shortTermLufs.toFixed(1))
                                                    : qsTr("— LUFS")
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
            }
        }

        PanicButton {}

        // Lista de cues (controles provisionales hasta la interfaz nueva).
        CButton {
            symbol: qsTr("GO")
            fontSmall: true
            enabled: CueList.standby < CueList.count
            Accessible.name: qsTr("Fire the next cue")
            onClicked: ControlCommands.go()
        }
        Text {
            text: CueList.count === 0 ? qsTr("No cues")
                  : (CueList.standby < CueList.count
                     ? qsTr("Next: %1").arg(CueList.cueData(CueList.standby).name)
                     : qsTr("End of cues"))
            color: CueList.active ? Theme.accent : Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideRight
            Layout.maximumWidth: 140
        }
        CButton {
            symbol: qsTr("CUES")
            fontSmall: true
            onClicked: cueDialog.open()
        }

        CueListDialog {
            id: cueDialog
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        OptionsArea {}
        PresetsArea {}
        WindowButtons {}
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderMid
    }
}
