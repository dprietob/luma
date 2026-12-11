import QtQuick

// Textos de las acciones y continuaciones de los cues (índices de CueList).
QtObject {
    readonly property var actions: [qsTr("Play"), qsTr("Fade in"), qsTr("Fade to"), qsTr("Fade out"), qsTr("Stop"), qsTr("Pause"), qsTr("Preset"), qsTr("Flow"), qsTr("Stop all")]
    readonly property var continues: [qsTr("Wait for GO"), qsTr("Auto-continue"), qsTr("Auto-follow")]

    function target(cue) {
        switch (cue.action) {
        case 6:
            return PresetManager.presetName(cue.preset) || qsTr("P%1").arg(cue.preset + 1);
        case 7:
            {
                const f = FlowManager.flows.find(x => x.id === cue.flowId);
                return f ? f.name : qsTr("No flow");
            }
        case 8:
            return qsTr("All channels");
        default:
            {
                const ch = AudioEngine.channelAt(cue.channel);
                return ch ? ch.name : qsTr("Channel %1").arg(cue.channel + 1);
            }
        }
    }

    function summary(cue) {
        let out = actions[cue.action] + " · " + target(cue);
        if (cue.action >= 1 && cue.action <= 3)
            out += " · " + Fmt.number(cue.seconds, 1) + " s";
        if (cue.action === 1 || cue.action === 2)
            out += " → " + Fmt.db(cue.targetDb);
        return out;
    }
}
