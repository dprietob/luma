import QtQuick
import QtQuick.Layouts

Rectangle {
    id: optionsArea
    color: Theme.bgBase

    implicitWidth: buttonsRow.implicitWidth
    implicitHeight: buttonsRow.implicitHeight

    RowLayout {
        id: buttonsRow
        anchors.fill: parent
        spacing: Theme.spacingS

        CButton {
            iconName: "devices"
            fontSmall: true
            onClicked: audioOutputDialog.open()
        }

        CButton {
            iconName: "number"
            fontSmall: true
            onClicked: channelCountDialog.open()
        }

        CButton {
            iconName: "reorder"
            fontSmall: true
            checkable: true
            checked: toolbar.reorderMode
            onToggled: toolbar.reorderMode = checked
        }

        CButton {
            iconName: "grid"
            fontSmall: true
            checkable: true
            checked: AudioEngine.gridMode
            onToggled: ControlCommands.setGridMode(checked)
        }

        CButton {
            iconName: "settings"
            fontSmall: true
            onClicked: preferencesDialog.open()
        }

        Item {
            Layout.preferredWidth: Theme.spacingXL
        }
    }

    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("audioOutput"))
        enabled: !AppSettings.capturing
        onActivated: audioOutputDialog.open()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("channelCount"))
        enabled: !AppSettings.capturing
        onActivated: channelCountDialog.open()
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("reorder"))
        enabled: !AppSettings.capturing
        onActivated: toolbar.reorderMode = !toolbar.reorderMode
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("grid"))
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.setGridMode(!AudioEngine.gridMode)
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("preferences"))
        enabled: !AppSettings.capturing
        onActivated: preferencesDialog.open()
    }

    AudioOutputDialog {
        id: audioOutputDialog
    }

    ChannelCountDialog {
        id: channelCountDialog
    }

    PreferencesDialog {
        id: preferencesDialog
    }
}
