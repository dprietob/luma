pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Preferencias · Control externo: OSC (recepción y respuesta de estado),
// MIDI (fuente y asignaciones con «aprender») y monitor de mensajes.
ColumnLayout {
    id: tab
    spacing: Theme.s4

    readonly property var actions: ExternalControl.actions
    readonly property string firstAddress: {
        const list = ExternalControl.localAddresses();
        return list.length > 0 ? list[0] : "127.0.0.1";
    }

    function actionIndex(id) {
        return Math.max(0, tab.actions.findIndex(a => a.id === id));
    }
    function actionOf(id) {
        return tab.actions[tab.actionIndex(id)];
    }
    // Opciones del destino según el tipo de acción; el índice es el valor de target
    // (canal: 0 = el seleccionado; preset y cue: desde 1, con un hueco en 0).
    function targetOptions(kind) {
        const out = [];
        if (kind === "channel") {
            out.push(qsTr("Selected channel"));
            for (let i = 0; i < AudioEngine.channelCount; ++i) {
                const ch = AudioEngine.channelAt(i);
                out.push(ch && ch.name.length > 0 ? qsTr("%1 · %2").arg(i + 1).arg(ch.name) : qsTr("Channel %1").arg(i + 1));
            }
        } else if (kind === "preset") {
            for (let p = 0; p < PresetManager.count; ++p)
                out.push(qsTr("%1 · %2").arg(p + 1).arg(PresetManager.presetName(p)));
        } else if (kind === "cue") {
            for (let c = 0; c < CueList.count; ++c) {
                const cue = CueList.cueData(c);
                out.push(qsTr("%1 · %2").arg(c + 1).arg(cue.name));
            }
        }
        return out;
    }

    // --- OSC ---
    LSectionTitle {
        text: qsTr("OSC")
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Receive OSC")
        hint: ExternalControl.oscError.length > 0 ? ExternalControl.oscError : ExternalControl.oscListening ? qsTr("Listening on %1:%2. Type this address and port in the lighting desk or the OSC app.").arg(tab.firstAddress).arg(ExternalControl.oscPort) : qsTr("A lighting desk, a tablet (TouchOSC, Open Stage Control) or another program can fire cues and control channels over the network.")
        LSwitch {
            checked: ExternalControl.oscEnabled
            accessibleName: qsTr("Receive OSC")
            onToggled: ExternalControl.oscEnabled = checked
        }
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Port")
        LNumberField {
            value: ExternalControl.oscPort
            decimals: 0
            minimum: 1024
            maximum: 65535
            implicitWidth: 110
            onCommitted: v => ExternalControl.oscPort = Math.round(v)
        }
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: ExternalControl.oscEnabled
        label: qsTr("Send state")
        hint: qsTr("Sends the cue in standby, the active preset and the state of each channel, so the desk or the tablet can show them.")
        LSwitch {
            checked: ExternalControl.feedbackEnabled
            accessibleName: qsTr("Send state")
            onToggled: ExternalControl.feedbackEnabled = checked
        }
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: ExternalControl.oscEnabled && ExternalControl.feedbackEnabled
        label: qsTr("Destination")
        hint: qsTr("Leave the address empty to reply to the device that sent the last message.")
        RowLayout {
            spacing: Theme.s2
            LTextField {
                implicitWidth: 170
                mono: true
                text: ExternalControl.feedbackHost
                placeholderText: qsTr("Last sender")
                accessibleName: qsTr("Destination address")
                onEditingFinished: ExternalControl.feedbackHost = text
            }
            LNumberField {
                value: ExternalControl.feedbackPort
                decimals: 0
                minimum: 1
                maximum: 65535
                implicitWidth: 100
                onCommitted: v => ExternalControl.feedbackPort = Math.round(v)
            }
        }
    }
    LCard {
        Layout.fillWidth: true
        implicitHeight: addrCol.implicitHeight + 2 * Theme.s3
        ColumnLayout {
            id: addrCol
            anchors.fill: parent
            anchors.margins: Theme.s3
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: qsTr("Addresses (numbers start at 1)")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
            Repeater {
                model: [["/luma/go", qsTr("GO")], ["/luma/back", qsTr("Previous cue to standby")], ["/luma/cue/3/go", qsTr("GO from cue 3")], ["/luma/preset/2", qsTr("Select preset 2")], ["/luma/stop · /luma/panic", qsTr("Stop all · panic")], ["/luma/channel/1/play", qsTr("Also pause, stop, toggle, fadein, fadeout, select")], ["/luma/channel/1/mute", qsTr("Also solo, pfl · no value toggles, 1/0 sets")], ["/luma/channel/1/volume −6", qsTr("Volume in dB · fader takes 0–1")], ["/luma/master/volume −3", qsTr("Master volume in dB · fader takes 0–1")]]
                delegate: RowLayout {
                    id: addrRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.s3
                    Text {
                        Layout.preferredWidth: 220
                        text: addrRow.modelData[0]
                        color: Theme.text
                        font.family: Theme.monoFamily
                        font.pixelSize: Theme.fontSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        text: addrRow.modelData[1]
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    // --- MIDI ---
    LSectionTitle {
        Layout.topMargin: Theme.s3
        text: qsTr("MIDI")
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: ExternalControl.midiSupported
        label: qsTr("Receive MIDI")
        hint: !ExternalControl.midiSupported ? qsTr("This build of Luma has no MIDI support (ALSA was not found).") : ExternalControl.midiError.length > 0 ? ExternalControl.midiError : qsTr("Pedals, pads and fader controllers. Notes, CC and program changes can fire any action below.")
        LSwitch {
            checked: ExternalControl.midiEnabled
            accessibleName: qsTr("Receive MIDI")
            onToggled: ExternalControl.midiEnabled = checked
        }
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: ExternalControl.midiEnabled && ExternalControl.midiOpen
        label: qsTr("Source")
        hint: {
            if (!ExternalControl.midiEnabled || !ExternalControl.midiOpen)
                return "";
            if (ExternalControl.midiConnected > 0)
                return qsTr("Connected to %n source(s).", "", ExternalControl.midiConnected);
            if (ExternalControl.midiSource.length > 0)
                return qsTr("Waiting for “%1”. It connects by itself when plugged in.").arg(ExternalControl.midiSource);
            return qsTr("No MIDI device found.");
        }
        RowLayout {
            spacing: Theme.s2
            LComboBox {
                id: sourceCombo
                implicitWidth: 240
                accessibleName: qsTr("MIDI source")
                // La fuente guardada sigue en la lista aunque esté desenchufada.
                readonly property var names: {
                    const list = ExternalControl.midiSources.slice();
                    if (ExternalControl.midiSource.length > 0 && list.indexOf(ExternalControl.midiSource) < 0)
                        list.push(ExternalControl.midiSource);
                    return [qsTr("All sources")].concat(list);
                }
                model: names
                currentIndex: ExternalControl.midiSource.length > 0 ? Math.max(0, names.indexOf(ExternalControl.midiSource)) : 0
                onActivated: i => ExternalControl.midiSource = i === 0 ? "" : names[i]
            }
            LButton {
                compact: true
                variant: "tertiary"
                iconPath: Icons.relocate
                accessibleName: qsTr("Search for MIDI devices")
                onClicked: ExternalControl.refreshMidiSources()
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        enabled: ExternalControl.midiSupported
        spacing: 4

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Assignments")
                color: Theme.text
                font.pixelSize: Theme.fontBase
            }
            LButton {
                compact: true
                iconPath: Icons.plus
                text: qsTr("Add")
                onClicked: {
                    const i = ExternalControl.addMidiBinding({
                        "action": "go"
                    });
                    if (ExternalControl.midiEnabled)
                        ExternalControl.learnMidi(i);
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: ExternalControl.midiBindings.length === 0
            text: qsTr("No assignments. Add one and press the pedal, pad or button you want to use.")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: ExternalControl.midiBindings
            delegate: RowLayout {
                id: bindRow
                required property var modelData
                required property int index
                readonly property var action: tab.actionOf(modelData.action)
                readonly property bool learningThis: ExternalControl.learning === index
                Layout.fillWidth: true
                spacing: Theme.s2

                LButton {
                    implicitWidth: 190
                    compact: true
                    mono: true
                    checkable: true
                    checked: bindRow.learningThis
                    text: bindRow.learningThis ? qsTr("Press a control…") : ExternalControl.describeTrigger(bindRow.modelData)
                    accessibleName: qsTr("MIDI message · click to learn")
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Click and press the control on the MIDI device")
                    onClicked: {
                        checked = Qt.binding(() => bindRow.learningThis);
                        if (bindRow.learningThis)
                            ExternalControl.cancelLearn();
                        else
                            ExternalControl.learnMidi(bindRow.index);
                    }
                }
                LComboBox {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 150
                    accessibleName: qsTr("Action")
                    model: tab.actions.map(a => a.label)
                    currentIndex: tab.actionIndex(bindRow.modelData.action)
                    onActivated: i => {
                        const a = tab.actions[i];
                        ExternalControl.setMidiBinding(bindRow.index, {
                            "action": a.id,
                            "target": a.target === "channel" ? Math.max(0, bindRow.modelData.target) : Math.max(1, bindRow.modelData.target)
                        });
                    }
                }
                LComboBox {
                    id: targetCombo
                    readonly property string kind: bindRow.action ? bindRow.action.target : "none"
                    readonly property var options: (PresetManager.presets, CueList.count, AudioEngine.channelCount, tab.targetOptions(kind))
                    readonly property int offset: kind === "channel" ? 0 : 1
                    visible: kind !== "none"
                    implicitWidth: 170
                    accessibleName: qsTr("Target")
                    model: options
                    currentIndex: Math.min(options.length - 1, Math.max(0, bindRow.modelData.target - offset))
                    onActivated: i => ExternalControl.setMidiBinding(bindRow.index, {
                            "target": i + targetCombo.offset
                        })
                }
                Item {
                    visible: targetCombo.kind === "none"
                    implicitWidth: 170
                }
                LButton {
                    compact: true
                    variant: "tertiary"
                    iconPath: Icons.trash
                    iconSize: 13
                    accessibleName: qsTr("Remove assignment")
                    onClicked: ExternalControl.removeMidiBinding(bindRow.index)
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: ExternalControl.midiBindings.length > 0
            text: qsTr("Faders only act after reaching the current volume, so the level never jumps when you touch them.")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }

    // --- Monitor ---
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.s3
        LSectionTitle {
            Layout.fillWidth: true
            text: qsTr("Received messages")
        }
        LButton {
            compact: true
            variant: "tertiary"
            text: qsTr("Clear")
            enabled: ExternalControl.monitor.length > 0
            onClicked: ExternalControl.clearMonitor()
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 150
        radius: Theme.radiusButton
        color: Theme.bg
        border.color: Theme.border
        ListView {
            id: monitorList
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            model: ExternalControl.monitor
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: msgRow
                required property var modelData
                width: monitorList.width
                spacing: Theme.s2
                Text {
                    text: msgRow.modelData.time
                    color: Theme.textMuted
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.preferredWidth: 34
                    text: msgRow.modelData.source
                    color: Theme.textSecondary
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.fillWidth: true
                    text: msgRow.modelData.text
                    color: msgRow.modelData.handled ? Theme.text : Theme.textMuted
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
                Text {
                    visible: !msgRow.modelData.handled
                    text: qsTr("ignored")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall
                }
            }
            Text {
                anchors.centerIn: parent
                visible: monitorList.count === 0
                text: qsTr("Nothing received yet.")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
            }
        }
    }
}
