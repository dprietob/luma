import QtQuick
import QtQuick.Layouts

// Pestaña «Región»: qué parte de la pista suena. Arrastrar sobre la forma de
// onda marca la región; los campos permiten ajustarla al décimo de segundo.
ColumnLayout {
    id: region
    property var timeline: null
    property int channelId: -1
    property real position: -1 // cabezal (fracción), −1 sin reproducir
    // Forma de onda a mostrar cuando la línea de tiempo no tiene voz (nodos de flow).
    property var peaksOverride: []
    readonly property real duration: timeline ? timeline.durationSeconds : 0
    spacing: Theme.s4

    function setStart(f) {
        if (region.channelId >= 0)
            ControlCommands.setRegionStart(region.channelId, f);
        else
            region.timeline.setStart(f); // borrador del nodo de flow
    }
    function setEnd(f) {
        if (region.channelId >= 0)
            ControlCommands.setRegionEnd(region.channelId, f);
        else
            region.timeline.setEnd(f); // borrador del nodo de flow
    }
    function setEnabled(on) {
        if (region.channelId >= 0)
            ControlCommands.setRegionEnabled(region.channelId, on);
        else
            region.timeline.regionEnabled = on; // borrador del nodo de flow
    }

    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Play only the region")
        hint: qsTr("Playback starts at the start mark and ends at the end mark.")
        LSwitch {
            checked: region.timeline ? region.timeline.regionEnabled : false
            accessibleName: qsTr("Play only the region")
            onToggled: region.setEnabled(checked)
        }
    }

    WaveformItem {
        Layout.fillWidth: true
        Layout.preferredHeight: 96
        peaks: region.peaksOverride && region.peaksOverride.length > 0 ? region.peaksOverride : (region.timeline ? region.timeline.waveform : [])
        progress: Math.max(0, region.position)
        regionStart: region.timeline && region.timeline.hasStart ? region.timeline.start : -1
        regionEnd: region.timeline && region.timeline.hasEnd ? region.timeline.end : -1
        regionEditable: true
        bars: 90
        playedColor: Theme.fading
        pendingColor: Theme.borderActive
        cursorColor: Theme.text
        backgroundColor: Theme.bg
        regionColor: Theme.tint(Theme.accent, region.timeline && region.timeline.regionEnabled ? 0.2 : 0.08)
        onSeekRequested: f => {
            if (region.channelId >= 0)
                ControlCommands.setPlayhead(region.channelId, f * region.duration);
        }
        onRegionRequested: (a, b) => {
            region.setStart(a);
            region.setEnd(b);
            region.setEnabled(true);
        }
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: Theme.s2
        rowSpacing: Theme.s2

        Text {
            text: qsTr("Start")
            color: Theme.textSecondary
            font.pixelSize: 12
        }
        LNumberField {
            Layout.fillWidth: true
            value: region.timeline && region.timeline.hasStart ? region.timeline.start * region.duration : 0
            minimum: 0
            maximum: region.duration
            unit: "s"
            accessibleName: qsTr("Region start in seconds")
            onCommitted: v => region.setStart(region.duration > 0 ? v / region.duration : 0)
        }
        LButton {
            compact: true
            variant: "tertiary"
            text: qsTr("Clear")
            enabled: region.timeline && region.timeline.hasStart
            onClicked: region.channelId >= 0 ? ControlCommands.clearRegionStart(region.channelId) : region.timeline.clearStart() // borrador del nodo de flow
        }
        Text {
            text: qsTr("End")
            color: Theme.textSecondary
            font.pixelSize: 12
        }
        LNumberField {
            Layout.fillWidth: true
            value: region.timeline && region.timeline.hasEnd ? region.timeline.end * region.duration : region.duration
            minimum: 0
            maximum: region.duration
            unit: "s"
            accessibleName: qsTr("Region end in seconds")
            onCommitted: v => region.setEnd(region.duration > 0 ? v / region.duration : 1)
        }
        LButton {
            compact: true
            variant: "tertiary"
            text: qsTr("Clear")
            enabled: region.timeline && region.timeline.hasEnd
            onClicked: region.channelId >= 0 ? ControlCommands.clearRegionEnd(region.channelId) : region.timeline.clearEnd() // borrador del nodo de flow
        }
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("Duration %1 · region %2").arg(Fmt.time(region.duration, true)).arg(Fmt.time(region.timeline ? region.timeline.regionSeconds : 0, true))
        color: Theme.textSecondary
        font.family: Theme.monoFamily
        font.pixelSize: Theme.fontSmall
    }
    LButton {
        compact: true
        text: qsTr("Reset region")
        onClicked: region.channelId >= 0 ? ControlCommands.resetRegion(region.channelId) : region.timeline.reset() // borrador del nodo de flow
    }
}
