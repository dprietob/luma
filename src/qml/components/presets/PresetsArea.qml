import QtQml
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Rectangle {
    id: presetsArea
    color: Theme.bgBase

    implicitWidth: buttonsRow.implicitWidth
    implicitHeight: buttonsRow.implicitHeight

    RowLayout {
        id: buttonsRow
        anchors.fill: parent
        spacing: Theme.spacingS

        Repeater {
            model: PresetManager.count
            delegate: PresetButton {
                index: modelData
                onActivationRequested: i => {
                    confirmDialog.targetPreset = i;
                    confirmDialog.open();
                }
                onContextRequested: i => {
                    presetsArea.menuTarget = i;
                    presetMenu.popup();
                }
            }
        }

        Item {
            Layout.preferredWidth: Theme.spacingXL
        }
    }

    Instantiator {
        model: 10
        delegate: Shortcut {
            required property int index
            sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("preset" + (index + 1)))
            enabled: !AppSettings.capturing
            onActivated: {
                if (index >= PresetManager.count)
                    return;
                confirmDialog.targetPreset = index;
                confirmDialog.open();
            }
        }
    }

    PresetDialog {
        id: confirmDialog
    }

    // Nombre y color del preset (controles provisionales).
    property int menuTarget: 0

    CMenu {
        id: presetMenu
        CMenuItem {
            text: qsTr("Rename…")
            onTriggered: {
                renameField.text = PresetManager.presetName(presetsArea.menuTarget);
                renamePopup.open();
                renameField.selectAll();
                renameField.forceActiveFocus();
            }
        }
        CMenuItem {
            text: qsTr("Set color…")
            onTriggered: presetColorDialog.open()
        }
        CMenuItem {
            text: qsTr("Reset color")
            onTriggered: ControlCommands.resetPresetColor(presetsArea.menuTarget)
        }
    }

    Popup {
        id: renamePopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        modal: true
        padding: Theme.spacingL
        background: Rectangle {
            color: Theme.bgPanel
            border.color: Theme.borderBright
            border.width: 2
            radius: Theme.radiusXS
        }
        contentItem: CTextField {
            id: renameField
            implicitWidth: 240
            onAccepted: {
                ControlCommands.renamePreset(presetsArea.menuTarget, text);
                renamePopup.close();
            }
        }
    }

    ColorDialog {
        id: presetColorDialog
        title: qsTr("Preset color")
        onAccepted: ControlCommands.setPresetColor(presetsArea.menuTarget, selectedColor)
    }
}
