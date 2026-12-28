pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Preferencias · Mesa de control: conexión con la mesa física (o su
// simulador), pulsaciones largas, brillo, calibración y mapa de controles.
ColumnLayout {
    id: tab
    spacing: Theme.s4

    readonly property bool connected: ControlSurface.status === 3
    readonly property var statusTones: [Theme.textMuted, Theme.paused, Theme.paused, Theme.playing, Theme.danger, Theme.danger]

    Component.onCompleted: ControlSurface.refreshPorts()

    // --- Conexión ---
    LSectionTitle {
        text: qsTr("Connection")
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Use the control surface")
        hint: qsTr("The Raspberry Pi Pico surface over USB, or the simulator (luma-console-sim) to try it without hardware. If it is unplugged during the show, the audio keeps playing as it is.")
        LSwitch {
            checked: ControlSurface.enabled
            accessibleName: qsTr("Use the control surface")
            onToggled: ControlSurface.enabled = checked
        }
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: ControlSurface.enabled
        label: qsTr("Port")
        hint: qsTr("Automatic finds the Pico by its USB identifier, or the simulator if it is running.")
        RowLayout {
            spacing: Theme.s2
            LComboBox {
                id: portCombo
                implicitWidth: 260
                accessibleName: qsTr("Port")
                readonly property var names: [""].concat(ControlSurface.ports.map(p => p.name))
                model: [qsTr("Automatic")].concat(ControlSurface.ports.map(p => p.pico ? qsTr("%1 (Pico)").arg(p.label) : p.label))
                currentIndex: Math.max(0, names.indexOf(ControlSurface.port))
                onActivated: i => ControlSurface.port = names[i]
            }
            LButton {
                compact: true
                iconPath: Icons.relocate
                accessibleName: qsTr("Search for ports")
                ToolTip.visible: hovered
                ToolTip.text: accessibleName
                onClicked: ControlSurface.refreshPorts()
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.s2
        Rectangle {
            implicitWidth: 8
            implicitHeight: 8
            radius: 4
            color: tab.statusTones[ControlSurface.status] || Theme.textMuted
        }
        Text {
            Layout.fillWidth: true
            text: ControlSurface.statusText
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
        LButton {
            compact: true
            enabled: tab.connected
            text: qsTr("Test displays and LEDs")
            onClicked: ControlSurface.testDisplays()
        }
    }
    Text {
        Layout.fillWidth: true
        visible: ControlSurface.lastInput.length > 0
        text: qsTr("Last control: %1").arg(ControlSurface.lastInput)
        color: Theme.textMuted
        font.family: Theme.monoFamily
        font.pixelSize: Theme.fontSmall
        elide: Text.ElideRight
    }

    // --- Comportamiento ---
    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("Behaviour")
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Hold to change preset")
        hint: qsTr("How long PST− and PST+ must be held. A short press does nothing, so a preset never changes by accident.")
        LNumberField {
            value: ControlSurface.presetHoldMs
            decimals: 0
            minimum: 0
            maximum: 10000
            unit: "ms"
            implicitWidth: 110
            onCommitted: v => ControlSurface.presetHoldMs = Math.round(v)
        }
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Hold to leave show mode")
        hint: qsTr("A short press on FUNCTION turns show mode on; holding it this long turns it off.")
        LNumberField {
            value: ControlSurface.exitHoldMs
            decimals: 0
            minimum: 300
            maximum: 10000
            unit: "ms"
            implicitWidth: 110
            onCommitted: v => ControlSurface.exitHoldMs = Math.round(v)
        }
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Brightness")
        hint: qsTr("Displays and LEDs.")
        LSlider {
            implicitWidth: 180
            from: 0
            to: 15
            stepSize: 1
            format: v => Math.round(v)
            value: ControlSurface.brightness
            onMoved: v => ControlSurface.brightness = Math.round(v)
        }
    }

    // --- Faders y diales ---
    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("Faders and dials")
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Calibrate")
        hint: ControlSurface.calibrationStep === 1 ? qsTr("Step 1 of 2: pull every fader all the way down and turn every dial fully left, then press Next.") : ControlSurface.calibrationStep === 2 ? qsTr("Step 2 of 2: push every fader all the way up and turn every dial fully right, then press Finish.") : ControlSurface.calibrated ? qsTr("Calibrated. A fader mounted upside down is corrected here too.") : qsTr("Not calibrated: the full range of the converter is used.")
        RowLayout {
            spacing: Theme.s2
            LButton {
                compact: true
                visible: ControlSurface.calibrationStep === 0
                enabled: tab.connected
                text: qsTr("Calibrate…")
                onClicked: ControlSurface.startCalibration()
            }
            LButton {
                compact: true
                visible: ControlSurface.calibrationStep === 0 && ControlSurface.calibrated
                text: qsTr("Reset")
                onClicked: ControlSurface.resetCalibration()
            }
            LButton {
                compact: true
                visible: ControlSurface.calibrationStep > 0
                variant: "primary"
                text: ControlSurface.calibrationStep === 1 ? qsTr("Next") : qsTr("Finish")
                onClicked: ControlSurface.nextCalibrationStep()
            }
            LButton {
                compact: true
                visible: ControlSurface.calibrationStep > 0
                text: qsTr("Cancel")
                onClicked: ControlSurface.cancelCalibration()
            }
        }
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Dead zone")
        hint: qsTr("Converter steps (0–4095) a fader or dial must move before Luma reacts. Raise it if a still fader flickers.")
        LNumberField {
            value: ControlSurface.deadzone
            decimals: 0
            minimum: 0
            maximum: 200
            implicitWidth: 110
            onCommitted: v => ControlSurface.deadzone = Math.round(v)
        }
    }

    // --- Mapa de controles ---
    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("Control map")
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Which physical control does each function. If a button ended up somewhere else when building the surface, click its function and press or move the right control.")
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }
    RowLayout {
        spacing: Theme.s2
        LButton {
            compact: true
            text: qsTr("Export…")
            onClicked: {
                mapDialog.saving = true;
                mapDialog.open();
            }
        }
        LButton {
            compact: true
            text: qsTr("Import…")
            onClicked: {
                mapDialog.saving = false;
                mapDialog.open();
            }
        }
        LButton {
            compact: true
            text: qsTr("Default map")
            onClicked: ControlSurface.resetMap()
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: Theme.s3
        rowSpacing: Theme.s1
        Repeater {
            model: ControlSurface.controls
            delegate: RowLayout {
                id: mapRow
                required property var modelData
                readonly property bool learningThis: ControlSurface.learning === modelData.role
                Layout.fillWidth: true
                spacing: Theme.s2
                Text {
                    Layout.fillWidth: true
                    text: mapRow.modelData.label
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
                LButton {
                    implicitWidth: 92
                    compact: true
                    mono: true
                    checkable: true
                    checked: mapRow.learningThis
                    text: mapRow.learningThis ? (mapRow.modelData.analog ? qsTr("Move…") : qsTr("Press…")) : (mapRow.modelData.physical.length > 0 ? mapRow.modelData.physical : qsTr("—"))
                    accessibleName: qsTr("%1 · click to learn").arg(mapRow.modelData.label)
                    onClicked: {
                        checked = Qt.binding(() => mapRow.learningThis);
                        if (mapRow.learningThis)
                            ControlSurface.cancelLearn();
                        else
                            ControlSurface.learn(mapRow.modelData.role);
                    }
                }
            }
        }
    }

    FileDialog {
        id: mapDialog
        property bool saving: true
        title: saving ? qsTr("Export the control map") : qsTr("Import a control map")
        fileMode: saving ? FileDialog.SaveFile : FileDialog.OpenFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Control map (*.json)")]
        onAccepted: {
            if (saving)
                ControlSurface.exportMap(selectedFile);
            else
                ControlSurface.importMap(selectedFile);
        }
    }
}
