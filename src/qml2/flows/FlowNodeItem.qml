import QtQuick

// Nodo del lienzo de flows: canal (o el punto de inicio) con puerto de entrada
// a la izquierda y de salida a la derecha. Se arrastra con ajuste a la rejilla.
Item {
    id: node
    required property string nodeId
    property int channelId: -1
    property string label: ""
    property string detail: ""
    property bool isStart: false
    property bool selected: false
    property bool live: false          // el canal está sonando dentro del flow
    property bool inputHighlighted: false
    property int grid: 20

    width: isStart ? 120 : 168
    height: 56

    signal moved
    signal dragFinished
    signal clicked
    signal edgeStartRequested(real cx, real cy)
    signal edgeDragging(real cx, real cy)
    signal edgeDropped(real cx, real cy)

    onXChanged: node.moved()
    onYChanged: node.moved()

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusCard
        color: node.isStart ? Theme.tint(Theme.accent, 0.14) : Theme.panel
        border.width: node.selected || node.live ? 2 : 1
        border.color: node.selected ? Theme.accent : (node.live ? Theme.playing : (node.isStart ? Theme.accent : Theme.borderActive))

        Column {
            anchors.verticalCenter: parent.verticalCenter
            x: 16
            width: parent.width - 32
            spacing: 2
            Text {
                width: parent.width
                text: node.label
                color: node.isStart ? Theme.accentText : Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: node.detail.length > 0
                text: node.detail
                color: node.live ? Theme.playingText : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }

        MouseArea {
            anchors.fill: parent
            drag.target: node
            drag.threshold: 2
            cursorShape: Qt.SizeAllCursor
            onPressed: node.clicked()
            onReleased: {
                node.x = Math.max(0, Math.round(node.x / node.grid) * node.grid);
                node.y = Math.max(0, Math.round(node.y / node.grid) * node.grid);
                node.dragFinished();
            }
        }
    }

    Rectangle {
        visible: !node.isStart
        anchors.verticalCenter: parent.verticalCenter
        x: -width / 2
        width: 14
        height: 14
        radius: 7
        color: node.inputHighlighted ? Theme.accent : Theme.bg
        border.color: node.inputHighlighted ? Theme.accent : Theme.borderActive
        border.width: 2
    }

    Rectangle {
        id: outPort
        anchors.verticalCenter: parent.verticalCenter
        x: node.width - width / 2
        width: 16
        height: 16
        radius: 8
        color: portMouse.containsMouse || portMouse.pressed ? Theme.accent : Theme.bg
        border.color: Theme.accent
        border.width: 2
        MouseArea {
            id: portMouse
            anchors.fill: parent
            anchors.margins: -10
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.CrossCursor
            onPressed: {
                const c = node.mapToItem(node.parent, node.width, node.height / 2);
                node.edgeStartRequested(c.x, c.y);
            }
            onPositionChanged: mouse => {
                const p = portMouse.mapToItem(node.parent, mouse.x, mouse.y);
                node.edgeDragging(p.x, p.y);
            }
            onReleased: mouse => {
                const p = portMouse.mapToItem(node.parent, mouse.x, mouse.y);
                node.edgeDropped(p.x, p.y);
            }
        }
    }
}
