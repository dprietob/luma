pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Presets como control segmentado: los cinco primeros visibles, el resto en
// «+N». Clic derecho: renombrar y color. Punto = cambios sin guardar.
Rectangle {
    id: sel
    readonly property int shown: Math.min(PresetManager.count, 5)
    property int menuTarget: 0
    signal presetRequested(int index)

    implicitHeight: 36
    implicitWidth: row.implicitWidth + 6
    radius: Theme.radiusButton
    color: Theme.bg
    border.color: Theme.border
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Presets")

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
        Repeater {
            model: sel.shown
            delegate: PresetChip {
                required property int index
                presetIndex: index
            }
        }
        LButton {
            visible: PresetManager.count > sel.shown
            compact: true
            variant: "tertiary"
            implicitHeight: 30
            text: "+" + (PresetManager.count - sel.shown)
            accessibleName: qsTr("More presets")
            onClicked: moreMenu.popup()
            LMenu {
                id: moreMenu
                Repeater {
                    model: Math.max(0, PresetManager.count - sel.shown)
                    delegate: LMenuItem {
                        required property int index
                        readonly property int presetIndex: index + sel.shown
                        text: (presetIndex + 1) + " · " + PresetManager.presetName(presetIndex)
                        checkable: true
                        checked: PresetManager.activePreset === presetIndex
                        onTriggered: sel.presetRequested(presetIndex)
                    }
                }
            }
        }
    }

    // Atajos preset1…preset10
    Instantiator {
        model: 10
        delegate: Shortcut {
            required property int index
            sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("preset" + (index + 1)))
            enabled: !AppSettings.capturing && index < PresetManager.count
            onActivated: sel.presetRequested(index)
        }
    }

    component PresetChip: Button {
        id: chip
        property int presetIndex: 0
        readonly property var info: PresetManager.presets[presetIndex] || ({})
        readonly property bool active: PresetManager.activePreset === presetIndex
        readonly property bool hasColor: info.color !== undefined && info.color.a > 0
        height: 30
        leftPadding: 10
        rightPadding: 10
        enabled: !FlowManager.running
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: (info.name || qsTr("P%1").arg(presetIndex + 1)) + (info.dirty ? " · " + qsTr("unsaved changes") : "")
        Accessible.checked: active
        ToolTip.visible: hovered
        ToolTip.text: Accessible.name
        onClicked: sel.presetRequested(presetIndex)
        contentItem: Row {
            spacing: 6
            Rectangle {
                visible: chip.hasColor
                anchors.verticalCenter: parent.verticalCenter
                width: 8
                height: 8
                radius: 2
                color: chip.hasColor ? chip.info.color : "transparent"
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.info.name && chip.info.name.length > 0 ? (chip.info.name.length > 10 ? chip.info.name.slice(0, 9) + "…" : chip.info.name) : qsTr("P%1").arg(chip.presetIndex + 1)
                color: chip.active ? Theme.textOnAccent : (chip.enabled ? Theme.text : Theme.textMuted)
                font.pixelSize: 12
                font.weight: chip.active ? Font.Bold : Font.Medium
            }
            Rectangle {
                visible: chip.info.dirty === true
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 6
                radius: 3
                color: chip.active ? Theme.textOnAccent : Theme.paused
            }
        }
        background: Rectangle {
            radius: Theme.radiusControl
            color: chip.active ? Theme.accent : (chip.hovered ? Theme.raised : "transparent")
            LFocusRing {
                target: chip
                radius_: Theme.radiusControl
            }
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            enabled: !ControlCommands.showMode
            onTapped: {
                sel.menuTarget = chip.presetIndex;
                presetMenu.popup();
            }
        }
    }

    LMenu {
        id: presetMenu
        LMenuItem {
            text: qsTr("Rename…")
            onTriggered: {
                renameField.text = PresetManager.presetName(sel.menuTarget);
                renameDialog.open();
            }
        }
        LMenuItem {
            text: qsTr("Set color…")
            onTriggered: colorDialog.open()
        }
        LMenuItem {
            text: qsTr("Reset color")
            onTriggered: ControlCommands.resetPresetColor(sel.menuTarget)
        }
    }

    LDialog {
        id: renameDialog
        title: qsTr("Rename preset %1").arg(sel.menuTarget + 1)
        acceptText: qsTr("Rename")
        LTextField {
            id: renameField
            Layout.fillWidth: true
            accessibleName: qsTr("Preset name")
            onAccepted: renameDialog.accept()
        }
        onOpened: {
            renameField.selectAll();
            renameField.forceActiveFocus();
        }
        onAccepted: ControlCommands.renamePreset(sel.menuTarget, renameField.text)
    }

    ColorDialog {
        id: colorDialog
        title: qsTr("Preset color")
        onAccepted: ControlCommands.setPresetColor(sel.menuTarget, selectedColor)
    }
}
