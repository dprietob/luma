import QtQuick
import QtQuick.Controls.Basic

// Indicador pequeño de estado (bucle, EQ, efectos): apagado en gris, encendido
// con el color del estado. Clicable, con tooltip que explica su estado.
AbstractButton {
    id: ind
    property string iconPath: ""
    property bool active: false
    property color tone: Theme.accent
    property color textTone: Theme.accentText
    property string tip: ""

    implicitHeight: 22
    implicitWidth: row.implicitWidth + 14
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: ind.tip.length > 0 ? ind.tip : ind.text

    ToolTip.visible: ind.hovered && ind.tip.length > 0
    ToolTip.delay: 500
    ToolTip.text: ind.tip

    contentItem: Item {}
    background: Rectangle {
        radius: 4
        color: ind.active ? Theme.tint(ind.tone, 0.15) : (ind.hovered ? Theme.raisedHover : "transparent")
        border.color: ind.active ? ind.tone : Theme.border
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 4
            LIcon {
                visible: ind.iconPath.length > 0
                anchors.verticalCenter: parent.verticalCenter
                path: ind.iconPath
                size: 12
                color: ind.active ? ind.textTone : Theme.textMuted
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: ind.text
                color: ind.active ? ind.textTone : Theme.textMuted
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }
        LFocusRing {
            target: ind
            radius_: 4
        }
    }
}
