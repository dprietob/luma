import QtQuick
import QtQuick.Layouts

// Propiedades de un enlace: cuándo se dispara y qué hace en origen y destino.
ColumnLayout {
    id: props
    property var edge: null
    property string fromLabel: ""
    property string toLabel: ""
    signal edited(var patch)
    signal deleted

    readonly property var triggerKeys: ["immediate", "elapsed", "beforeEnd", "finish"]
    readonly property var originKeys: ["none", "fadeOut", "stop"]
    readonly property var targetKeys: ["play", "fadeIn"]
    readonly property bool fromStart: edge ? edge.from === "start" : false

    spacing: Theme.s3

    Text {
        text: qsTr("Link")
        color: Theme.text
        font.pixelSize: Theme.fontMid
        font.weight: Font.DemiBold
    }
    Text {
        Layout.fillWidth: true
        text: props.fromLabel + "  →  " + props.toLabel
        color: Theme.textSecondary
        elide: Text.ElideRight
    }

    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("Trigger")
    }
    LSegmented {
        Layout.fillWidth: true
        compact: true
        accessibleName: qsTr("Trigger")
        model: props.fromStart ? [qsTr("Immediate"), qsTr("After")] : [qsTr("Immediate"), qsTr("After"), qsTr("Before end"), qsTr("On end")]
        currentIndex: props.edge ? props.triggerKeys.indexOf(props.edge.triggerType) : 0
        onActivated: i => props.edited({
                "triggerType": props.triggerKeys[i]
            })
    }
    RowLayout {
        visible: props.edge && (props.edge.triggerType === "elapsed" || props.edge.triggerType === "beforeEnd")
        Layout.fillWidth: true
        spacing: Theme.s2
        LNumberField {
            value: props.edge ? props.edge.triggerSeconds : 0
            minimum: 0
            maximum: 3600
            unit: "s"
            accessibleName: qsTr("Offset in seconds")
            onCommitted: v => props.edited({
                    "triggerSeconds": v
                })
        }
        Text {
            Layout.fillWidth: true
            text: props.edge && props.edge.triggerType === "beforeEnd" ? qsTr("before the source ends") : (props.fromStart ? qsTr("after the flow starts") : qsTr("after the source starts"))
            color: Theme.textSecondary
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
    }

    LSectionTitle {
        visible: !props.fromStart
        Layout.topMargin: Theme.s2
        text: qsTr("On the source")
    }
    LSegmented {
        visible: !props.fromStart
        Layout.fillWidth: true
        compact: true
        accessibleName: qsTr("Action on the source")
        model: [qsTr("Nothing"), qsTr("Fade out"), qsTr("Stop")]
        currentIndex: props.edge ? props.originKeys.indexOf(props.edge.originAction) : 0
        onActivated: i => props.edited({
                "originAction": props.originKeys[i]
            })
    }

    LSectionTitle {
        Layout.topMargin: Theme.s2
        text: qsTr("On the target")
    }
    LSegmented {
        Layout.fillWidth: true
        compact: true
        accessibleName: qsTr("Action on the target")
        model: [qsTr("Play"), qsTr("Fade in")]
        currentIndex: props.edge ? props.targetKeys.indexOf(props.edge.targetAction) : 0
        onActivated: i => props.edited({
                "targetAction": props.targetKeys[i]
            })
    }

    // Vista previa del cruce: origen bajando y destino subiendo.
    Canvas {
        id: preview
        Layout.fillWidth: true
        Layout.preferredHeight: 64
        Layout.topMargin: Theme.s2
        readonly property var e: props.edge
        onEChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.fillStyle = Theme.bg;
            ctx.fillRect(0, 0, width, height);
            if (!e)
                return;
            const h = height - 8, w = width;
            const tStart = e.triggerType === "immediate" ? 0.15 : (e.triggerType === "finish" ? 0.7 : 0.45);
            ctx.lineWidth = 2;
            if (!props.fromStart) {
                ctx.strokeStyle = Theme.textSecondary;
                ctx.beginPath();
                ctx.moveTo(0, 4);
                const xEnd = e.originAction === "none" ? (e.triggerType === "finish" ? tStart * w : w) : tStart * w;
                ctx.lineTo(xEnd, 4);
                if (e.originAction === "fadeOut")
                    ctx.lineTo(Math.min(w, xEnd + 0.25 * w), 4 + h);
                else if (e.originAction === "stop" || e.triggerType === "finish")
                    ctx.lineTo(xEnd, 4 + h);
                ctx.stroke();
            }
            ctx.strokeStyle = Theme.accent;
            ctx.beginPath();
            const x0 = tStart * w;
            ctx.moveTo(x0, 4 + h);
            if (e.targetAction === "fadeIn")
                ctx.lineTo(Math.min(w, x0 + 0.25 * w), 4);
            else
                ctx.lineTo(x0, 4);
            ctx.lineTo(w, 4);
            ctx.stroke();
        }
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Grey: source · orange: target")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
    }

    LButton {
        Layout.topMargin: Theme.s2
        variant: "danger"
        compact: true
        iconPath: Icons.trash
        text: qsTr("Delete link")
        onClicked: props.deleted()
    }
}
