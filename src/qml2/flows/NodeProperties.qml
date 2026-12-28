import QtQuick
import QtQuick.Layouts

// Propiedades de un nodo: cómo arranca su canal dentro del flow. Edita el
// borrador FlowNodeConfig; el editor lo guarda en el nodo al cambiar de selección.
ColumnLayout {
    id: props
    property string title: ""
    property bool loaded: false
    // Pista y región del canal en el preset del flow (PresetManager.channelInfo).
    property var channelInfo: ({})
    property var channelPeaks: []
    readonly property bool channelHasRegion: channelInfo && channelInfo.hasRegion === true
    property int tab: 0
    signal edited
    signal deleted

    spacing: Theme.s3

    Text {
        Layout.fillWidth: true
        text: props.title
        color: Theme.text
        font.pixelSize: Theme.fontMid
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    LTabBar {
        Layout.fillWidth: true
        model: [qsTr("Start"), qsTr("Effects"), qsTr("EQ"), qsTr("Region")]
        currentIndex: props.tab
        onActivated: i => props.tab = i
    }

    ColumnLayout {
        visible: props.tab === 0
        Layout.fillWidth: true
        spacing: Theme.s3
        LSlider {
            Layout.fillWidth: true
            label: qsTr("Initial volume")
            value: DbScale.toPosition(FlowNodeConfig.initialVolume)
            defaultValue: DbScale.toPosition(1)
            format: v => Fmt.gainDb(DbScale.fromPosition(v)) + " dB"
            onMoved: v => {
                FlowNodeConfig.initialVolume = DbScale.fromPosition(v);
                props.edited();
            }
        }
        LSlider {
            Layout.fillWidth: true
            label: qsTr("Pan")
            from: -1
            to: 1
            stepSize: 0.01
            defaultValue: 0
            value: FlowNodeConfig.pan
            format: v => Math.abs(v) < 0.005 ? qsTr("Center") : (v < 0 ? qsTr("L %1").arg(Math.round(-v * 100)) : qsTr("R %1").arg(Math.round(v * 100)))
            onMoved: v => {
                FlowNodeConfig.pan = v;
                props.edited();
            }
        }
        LSwitch {
            Layout.fillWidth: true
            text: qsTr("Loop")
            checked: FlowNodeConfig.loop
            onToggled: {
                FlowNodeConfig.loop = checked;
                props.edited();
            }
        }
        LSectionTitle {
            Layout.topMargin: Theme.s2
            text: qsTr("Fades")
        }
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Duration")
                color: Theme.text
            }
            LNumberField {
                value: FlowNodeConfig.fadeSeconds
                decimals: 0
                minimum: 0
                maximum: 60
                unit: "s"
                accessibleName: qsTr("Fade duration in seconds")
                onCommitted: v => {
                    FlowNodeConfig.fadeSeconds = Math.round(v);
                    props.edited();
                }
            }
        }
        FadeCurvePicker {
            Layout.fillWidth: true
            mode: FlowNodeConfig.fadeMode
            onSelected: m => {
                FlowNodeConfig.fadeMode = m;
                props.edited();
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Fade in to")
                color: Theme.text
            }
            LNumberField {
                value: DbScale.gainToDb(FlowNodeConfig.fadeMax)
                minimum: -96
                maximum: 0
                unit: "dB"
                accessibleName: qsTr("Fade in target in dB")
                onCommitted: v => {
                    FlowNodeConfig.fadeMax = DbScale.dbToGain(v);
                    props.edited();
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Fade out to")
                color: Theme.text
            }
            LNumberField {
                value: Math.max(-96, DbScale.gainToDb(FlowNodeConfig.fadeMin))
                minimum: -96
                maximum: 0
                unit: "dB"
                accessibleName: qsTr("Fade out target in dB")
                onCommitted: v => {
                    FlowNodeConfig.fadeMin = v <= -96 ? 0 : DbScale.dbToGain(v);
                    props.edited();
                }
            }
        }
    }

    EffectsEditor {
        visible: props.tab === 1
        Layout.fillWidth: true
        effects: FlowNodeConfig.effects
        channelId: -1
        onOpenEq: props.tab = 2
    }
    EqEditor {
        visible: props.tab === 2
        Layout.fillWidth: true
        effects: FlowNodeConfig.effects
        channelId: -1
    }
    ColumnLayout {
        visible: props.tab === 3
        Layout.fillWidth: true
        spacing: Theme.s3

        LSwitch {
            visible: props.channelHasRegion
            Layout.fillWidth: true
            text: qsTr("Use the channel region")
            checked: FlowNodeConfig.useChannelRegion
            onToggled: {
                FlowNodeConfig.useChannelRegion = checked;
                props.edited();
            }
        }
        Text {
            Layout.fillWidth: true
            text: {
                if (!props.channelHasRegion)
                    return qsTr("The channel has no region in this preset: set one for this node or leave the whole track.");
                const r = props.channelInfo.region || {};
                const d = props.channelInfo.durationSeconds || 0;
                const from = r.hasStart ? Fmt.time(r.start * d, true) : Fmt.time(0, true);
                const to = r.hasEnd ? Fmt.time(r.end * d, true) : Fmt.time(d, true);
                return FlowNodeConfig.useChannelRegion ? qsTr("The node plays the channel region: %1 – %2.").arg(from).arg(to) : qsTr("Channel region: %1 – %2. This node uses its own region instead.").arg(from).arg(to);
            }
            color: Theme.textSecondary
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
        RegionEditor {
            visible: !(props.channelHasRegion && FlowNodeConfig.useChannelRegion)
            Layout.fillWidth: true
            timeline: FlowNodeConfig.timeline
            channelId: -1
            peaksOverride: props.channelPeaks
        }
    }

    // Editar la región del nodo cuando el canal no tiene la suya la convierte en
    // región propia del nodo.
    Connections {
        target: FlowNodeConfig.timeline
        function onRegionEdited() {
            if (!props.loaded)
                return;
            if (!props.channelHasRegion)
                FlowNodeConfig.useChannelRegion = false;
            props.edited();
        }
    }

    LButton {
        Layout.topMargin: Theme.s2
        variant: "danger"
        compact: true
        iconPath: Icons.trash
        text: qsTr("Remove node")
        onClicked: props.deleted()
    }
}
