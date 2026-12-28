pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

// Edición de un cue. Cada cambio se aplica al momento (y se puede deshacer).
LDialog {
    id: dialog
    property var names: null
    property int index: -1
    property var cue: ({})

    function openFor(i) {
        if (i < 0 || i >= CueList.count)
            return;
        dialog.index = i;
        dialog.reload();
        dialog.open();
    }
    function reload() {
        dialog.cue = CueList.cueData(dialog.index);
    }
    function update(key, value) {
        const data = {};
        data[key] = value;
        ControlCommands.updateCue(dialog.cue.cueId !== undefined ? dialog.cue.cueId : dialog.cue.id, data);
        dialog.reload();
    }

    title: qsTr("Cue %1").arg(dialog.index + 1)
    acceptText: qsTr("Done")
    showReject: false
    // Las notas se guardan al salir del campo; al cerrar, también.
    onAboutToHide: if (notesArea.text !== (dialog.cue.notes || "") && dialog.index >= 0)
        dialog.update("notes", notesArea.text)
    width: 520

    readonly property int action: cue.action !== undefined ? cue.action : 0
    // Acciones de canal (0–5): pueden afectar a varios canales.
    readonly property bool channelAction: action <= 5
    readonly property var selectedChannels: cue.channels || [cue.channel || 0]

    function toggleChannel(ch) {
        const list = dialog.selectedChannels.slice();
        const at = list.indexOf(ch);
        if (at >= 0) {
            if (list.length === 1)
                return; // siempre al menos uno
            list.splice(at, 1);
        } else {
            list.push(ch);
        }
        list.sort((a, b) => a - b);
        dialog.update("channels", list);
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.s3
        rowSpacing: Theme.s3

        Text {
            text: qsTr("Name")
            color: Theme.textSecondary
        }
        LTextField {
            Layout.fillWidth: true
            text: dialog.cue.name || ""
            accessibleName: qsTr("Cue name")
            onEditingFinished: if (text !== dialog.cue.name)
                dialog.update("name", text)
        }
        Text {
            text: qsTr("Action")
            color: Theme.textSecondary
        }
        LComboBox {
            Layout.fillWidth: true
            accessibleName: qsTr("Action")
            model: dialog.names ? dialog.names.actions : []
            currentIndex: dialog.action
            onActivated: i => dialog.update("action", i)
        }
        Text {
            visible: dialog.action === 6 || dialog.action === 7
            text: dialog.action === 6 ? qsTr("Preset") : qsTr("Flow")
            color: Theme.textSecondary
        }
        LComboBox {
            visible: dialog.action === 6 || dialog.action === 7
            Layout.fillWidth: true
            accessibleName: qsTr("Target")
            model: {
                if (dialog.action === 6)
                    return PresetManager.presets.map((p, i) => (i + 1) + " · " + p.name);
                if (dialog.action === 7)
                    return FlowManager.flows.map(f => f.name);
                return [];
            }
            currentIndex: dialog.action === 6 ? (dialog.cue.preset || 0) : FlowManager.flows.findIndex(f => f.id === dialog.cue.flowId)
            onActivated: i => {
                if (dialog.action === 6)
                    dialog.update("preset", i);
                else
                    dialog.update("flowId", FlowManager.flows[i].id);
            }
        }
        // Canales: uno o varios, todos con el mismo tiempo y curva.
        Text {
            visible: dialog.channelAction
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 6
            text: qsTr("Channels")
            color: Theme.textSecondary
        }
        ColumnLayout {
            visible: dialog.channelAction
            Layout.fillWidth: true
            spacing: 4
            Flow {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: AudioEngine.channelCount
                    delegate: LButton {
                        id: chip
                        required property int index
                        readonly property var ch: AudioEngine.channelAt(chip.index)
                        compact: true
                        checkable: true
                        mono: true
                        implicitWidth: 38
                        text: String(chip.index + 1).padStart(2, "0")
                        checked: dialog.selectedChannels.indexOf(chip.index) >= 0
                        accessibleName: chip.ch && chip.ch.name.length > 0 ? qsTr("Channel %1 · %2").arg(chip.index + 1).arg(chip.ch.name) : qsTr("Channel %1").arg(chip.index + 1)
                        ToolTip.visible: chip.hovered
                        ToolTip.delay: 400
                        ToolTip.text: chip.accessibleName
                        onClicked: {
                            checked = Qt.binding(() => dialog.selectedChannels.indexOf(chip.index) >= 0);
                            dialog.toggleChannel(chip.index);
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                text: dialog.selectedChannels.map(i => {
                    const ch = AudioEngine.channelAt(i);
                    return ch && ch.name.length > 0 ? ch.name : qsTr("Channel %1").arg(i + 1);
                }).join(", ")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
        }
        // «Parar todo»: corte o fundido a silencio.
        Text {
            visible: dialog.action === 8
            text: qsTr("Fade out")
            color: Theme.textSecondary
        }
        LSwitch {
            visible: dialog.action === 8
            checked: !!dialog.cue.fadeAll
            accessibleName: qsTr("Fade everything out instead of cutting")
            onToggled: dialog.update("fadeAll", checked)
        }
        // «Reproducir»: opcionalmente fija el nivel antes de sonar.
        Text {
            visible: dialog.action === 0
            text: qsTr("Set level")
            color: Theme.textSecondary
        }
        LSwitch {
            visible: dialog.action === 0
            checked: !!dialog.cue.useLevel
            accessibleName: qsTr("Set the channel level before playing")
            onToggled: dialog.update("useLevel", checked)
        }
        Text {
            visible: dialog.action === 1 || dialog.action === 2 || (dialog.action === 0 && !!dialog.cue.useLevel)
            text: qsTr("Level")
            color: Theme.textSecondary
        }
        LNumberField {
            visible: dialog.action === 1 || dialog.action === 2 || (dialog.action === 0 && !!dialog.cue.useLevel)
            value: dialog.cue.targetDb || 0
            minimum: -100
            maximum: 6
            unit: "dB"
            accessibleName: qsTr("Target level in dB")
            onCommitted: v => dialog.update("targetDb", v)
        }
        Text {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            visible: dialog.action === 1 || (dialog.action === 0 && !!dialog.cue.useLevel)
            text: dialog.action === 1 ? qsTr("The channel starts from silence and rises to this level, even if it was already playing.") : qsTr("The channel is set to this level before it plays and stays there.")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
        Text {
            visible: (dialog.action >= 1 && dialog.action <= 3) || (dialog.action === 8 && !!dialog.cue.fadeAll)
            text: qsTr("Fade time")
            color: Theme.textSecondary
        }
        LNumberField {
            visible: (dialog.action >= 1 && dialog.action <= 3) || (dialog.action === 8 && !!dialog.cue.fadeAll)
            value: dialog.cue.seconds || 0
            minimum: 0
            maximum: 600
            unit: "s"
            accessibleName: qsTr("Fade time in seconds")
            onCommitted: v => dialog.update("seconds", v)
        }
        // Curva del fundido (las mismas que en los botones de fade de las tiras).
        Text {
            visible: (dialog.action >= 1 && dialog.action <= 3) || (dialog.action === 8 && !!dialog.cue.fadeAll)
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 6
            text: qsTr("Curve")
            color: Theme.textSecondary
        }
        FadeCurvePicker {
            visible: (dialog.action >= 1 && dialog.action <= 3) || (dialog.action === 8 && !!dialog.cue.fadeAll)
            Layout.fillWidth: true
            compact: true
            mode: dialog.cue.curve || 0
            onSelected: m => dialog.update("curve", m)
        }
        Text {
            text: qsTr("Wait before")
            color: Theme.textSecondary
        }
        LNumberField {
            value: dialog.cue.preWait || 0
            minimum: 0
            maximum: 3600
            unit: "s"
            accessibleName: qsTr("Wait before in seconds")
            onCommitted: v => dialog.update("preWait", v)
        }
        Text {
            text: qsTr("Then")
            color: Theme.textSecondary
        }
        LComboBox {
            Layout.fillWidth: true
            accessibleName: qsTr("What happens next")
            model: dialog.names ? dialog.names.continues : []
            currentIndex: dialog.cue.continueMode || 0
            onActivated: i => dialog.update("continueMode", i)
        }
        // Qué significa «acabar» para esta acción.
        Text {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            visible: (dialog.cue.continueMode || 0) !== 0
            text: {
                const mode = dialog.cue.continueMode || 0;
                if (mode === 1)
                    return qsTr("The next cue fires at the same time as this one (after its wait).");
                switch (dialog.action) {
                case 0:
                    return qsTr("The next cue fires when this track ends (right away if the channel loops).");
                case 1:
                    return qsTr("The next cue fires when this track ends (when the fade ends if the channel loops).");
                case 2:
                case 3:
                    return qsTr("The next cue fires when the fade ends.");
                case 7:
                    return qsTr("The next cue fires when the flow ends.");
                default:
                    return qsTr("This action is instantaneous: the next cue fires right away.");
                }
            }
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }

    // Notas: el pie del guion o lo que haya que vigilar antes del GO.
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Text {
            text: qsTr("Notes")
            color: Theme.textSecondary
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 74
            radius: Theme.radiusControl
            color: Theme.bg
            border.color: notesArea.activeFocus ? Theme.accent : Theme.border
            ScrollView {
                anchors.fill: parent
                anchors.margins: 1
                TextArea {
                    id: notesArea
                    text: dialog.cue.notes || ""
                    placeholderText: qsTr("Cue line, what to watch for…")
                    placeholderTextColor: Theme.textMuted
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    wrapMode: TextEdit.Wrap
                    background: null
                    Accessible.name: qsTr("Cue notes")
                    onActiveFocusChanged: if (!activeFocus && text !== (dialog.cue.notes || ""))
                        dialog.update("notes", text)
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        LButton {
            compact: true
            variant: "danger"
            text: qsTr("Delete cue")
            onClicked: {
                ControlCommands.removeCue(dialog.cue.cueId !== undefined ? dialog.cue.cueId : dialog.cue.id);
                dialog.close();
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }
}
