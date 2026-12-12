import QtQuick
import QtQuick.Layouts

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
    width: 520

    readonly property int action: cue.action !== undefined ? cue.action : 0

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
            visible: dialog.action !== 8
            text: dialog.action === 6 ? qsTr("Preset") : (dialog.action === 7 ? qsTr("Flow") : qsTr("Channel"))
            color: Theme.textSecondary
        }
        LComboBox {
            visible: dialog.action !== 8
            Layout.fillWidth: true
            accessibleName: qsTr("Target")
            model: {
                if (dialog.action === 6)
                    return PresetManager.presets.map((p, i) => (i + 1) + " · " + p.name);
                if (dialog.action === 7)
                    return FlowManager.flows.map(f => f.name);
                const out = [];
                for (let i = 0; i < AudioEngine.channelCount; ++i)
                    out.push((i + 1) + " · " + AudioEngine.channelAt(i).name);
                return out;
            }
            currentIndex: dialog.action === 6 ? (dialog.cue.preset || 0) : (dialog.action === 7 ? FlowManager.flows.findIndex(f => f.id === dialog.cue.flowId) : (dialog.cue.channel || 0))
            onActivated: i => {
                if (dialog.action === 6)
                    dialog.update("preset", i);
                else if (dialog.action === 7)
                    dialog.update("flowId", FlowManager.flows[i].id);
                else
                    dialog.update("channel", i);
            }
        }
        Text {
            visible: dialog.action === 1 || dialog.action === 2
            text: qsTr("Level")
            color: Theme.textSecondary
        }
        LNumberField {
            visible: dialog.action === 1 || dialog.action === 2
            value: dialog.cue.targetDb || 0
            minimum: -100
            maximum: 6
            unit: "dB"
            accessibleName: qsTr("Target level in dB")
            onCommitted: v => dialog.update("targetDb", v)
        }
        Text {
            visible: dialog.action >= 1 && dialog.action <= 3
            text: qsTr("Fade time")
            color: Theme.textSecondary
        }
        LNumberField {
            visible: dialog.action >= 1 && dialog.action <= 3
            value: dialog.cue.seconds || 0
            minimum: 0
            maximum: 600
            unit: "s"
            accessibleName: qsTr("Fade time in seconds")
            onCommitted: v => dialog.update("seconds", v)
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
