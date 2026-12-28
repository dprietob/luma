pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Efectos de un canal: la cadena (EQ y reverb) en el orden
// en que se aplica, reordenable, y el tono y la velocidad aparte. Con un canal
// de la mezcla los cambios pasan por ControlCommands (se pueden deshacer); con
// channelId −1 se edita directamente un borrador (configuración de un nodo de flow).
ColumnLayout {
    id: editor

    property var effects: null
    property int channelId: -1
    signal openEq

    spacing: Theme.s3

    function set(name, value) {
        if (!editor.effects)
            return;
        if (editor.channelId >= 0)
            ControlCommands.setEffect(editor.channelId, name, value);
        else
            editor.effects[name] = value;
    }
    function reset(which) {
        if (!editor.effects)
            return;
        if (editor.channelId >= 0) {
            ControlCommands.resetEffect(editor.channelId, which);
            return;
        }
        const fn = {
            "reverb": "resetReverb",
            "pitch": "resetPitch",
            "speed": "resetSpeed",
            "eq": "resetEq"
        }[which];
        editor.effects[fn]();
    }
    function moveStage(from, to) {
        if (!editor.effects || to < 0 || to >= editor.effects.chainOrder.length)
            return;
        const order = editor.effects.chainOrder.slice();
        const stage = order.splice(from, 1)[0];
        order.splice(to, 0, stage);
        if (editor.channelId >= 0)
            ControlCommands.setChainOrder(editor.channelId, order);
        else
            editor.effects.chainOrder = order; // borrador del nodo de flow
    }

    readonly property var stageTitles: ({
            "eq": qsTr("Equalizer"),
            "reverb": qsTr("Reverb")
        })

    LSectionTitle {
        text: qsTr("Effect chain")
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("The signal goes through the effects from top to bottom. Use the arrows to change the order.")
        color: Theme.textSecondary
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }

    Repeater {
        model: editor.effects ? editor.effects.chainOrder : []
        delegate: EffectCard {
            id: card
            required property int index
            required property string modelData
            Layout.fillWidth: true
            title: (index + 1) + " · " + editor.stageTitles[modelData]
            enabledKey: modelData + "Enabled"
            active: editor.effects ? editor.effects[enabledKey] === true : false
            canMoveUp: index > 0
            canMoveDown: editor.effects && index < editor.effects.chainOrder.length - 1
            onToggled: on => editor.set(card.enabledKey, on)
            onMoveRequested: delta => editor.moveStage(card.index, card.index + delta)
            onResetRequested: editor.reset(card.modelData)

            Loader {
                Layout.fillWidth: true
                sourceComponent: {
                    switch (card.modelData) {
                    case "reverb":
                        return reverbParams;
                    default:
                        return eqSummary;
                    }
                }
            }
        }
    }

    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("Pitch and speed")
    }
    EffectCard {
        Layout.fillWidth: true
        title: qsTr("Pitch")
        reorderable: false
        active: editor.effects ? editor.effects.pitchEnabled : false
        onToggled: on => editor.set("pitchEnabled", on)
        onResetRequested: editor.reset("pitch")
        LSlider {
            Layout.fillWidth: true
            label: qsTr("Semitones")
            from: -12
            to: 12
            stepSize: 1
            defaultValue: 0
            value: editor.effects ? editor.effects.pitchSemitones : 0
            format: v => (v > 0 ? "+" : "") + Fmt.number(v, 0) + " st"
            onMoved: v => editor.set("pitchSemitones", v)
        }
    }
    EffectCard {
        Layout.fillWidth: true
        title: qsTr("Speed")
        reorderable: false
        active: editor.effects ? editor.effects.speedEnabled : false
        onToggled: on => editor.set("speedEnabled", on)
        onResetRequested: editor.reset("speed")
        LSlider {
            Layout.fillWidth: true
            label: qsTr("Tempo")
            from: 0.5
            to: 2.0
            stepSize: 0.01
            defaultValue: 1
            value: editor.effects ? editor.effects.speedTempo : 1
            format: v => "×" + Fmt.number(v, 2)
            onMoved: v => editor.set("speedTempo", v)
        }
    }

    Component {
        id: reverbParams
        ColumnLayout {
            spacing: Theme.s3
            LSlider {
                Layout.fillWidth: true
                label: qsTr("Room")
                value: editor.effects ? editor.effects.reverbRoomSize : 0
                defaultValue: 0.5
                format: v => Fmt.number(v * 100, 0) + " %"
                onMoved: v => editor.set("reverbRoomSize", v)
            }
            LSlider {
                Layout.fillWidth: true
                label: qsTr("Damping")
                value: editor.effects ? editor.effects.reverbDamping : 0
                defaultValue: 0.5
                format: v => Fmt.number(v * 100, 0) + " %"
                onMoved: v => editor.set("reverbDamping", v)
            }
            LSlider {
                Layout.fillWidth: true
                label: qsTr("Mix")
                value: editor.effects ? editor.effects.reverbMix : 0
                defaultValue: 0.3
                format: v => Fmt.number(v * 100, 0) + " %"
                onMoved: v => editor.set("reverbMix", v)
            }
        }
    }
    Component {
        id: eqSummary
        LButton {
            compact: true
            variant: "secondary"
            text: qsTr("Edit bands…")
            onClicked: editor.openEq()
        }
    }
}
