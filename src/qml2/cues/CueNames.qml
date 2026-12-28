import QtQuick

// Textos de las acciones y continuaciones de los cues (índices de CueList).
QtObject {
    readonly property var actions: [qsTr("Play"), qsTr("Fade in"), qsTr("Fade to"), qsTr("Fade out"), qsTr("Stop"), qsTr("Pause"), qsTr("Preset"), qsTr("Flow"), qsTr("Stop all")]
    readonly property var continues: [qsTr("Wait for GO"), qsTr("Auto-continue"), qsTr("Auto-follow")]
    // La descripción de cada cue la da CueList.describe() (también en la hoja de cues).
}
