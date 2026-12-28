pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Pestañas. style: "pill" (columna izquierda) o "underline" (panel derecho).
Item {
    id: tabs
    property var model: []
    property int currentIndex: 0
    property string style: "underline"
    signal activated(int index)

    implicitHeight: tabs.style === "pill" ? 32 : 34
    Accessible.role: Accessible.PageTabList

    Row {
        anchors.fill: parent
        spacing: tabs.style === "pill" ? 4 : 2
        Repeater {
            model: tabs.model
            delegate: Button {
                id: tab
                required property int index
                required property var modelData
                readonly property bool active: index === tabs.currentIndex
                width: tabs.style === "pill" ? (tabs.width - 4 * (tabs.model.length - 1)) / tabs.model.length : implicitWidth
                height: tabs.height
                leftPadding: 10
                rightPadding: 10
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                Accessible.role: Accessible.PageTab
                Accessible.name: String(modelData)
                Accessible.selected: active
                onClicked: tabs.activated(index)
                contentItem: Text {
                    text: String(tab.modelData)
                    color: tab.active || tab.hovered ? Theme.text : Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: tab.active ? Font.DemiBold : Font.Medium
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: tabs.style === "pill" ? Theme.radiusControl : 0
                    color: tabs.style === "pill" && tab.active ? Theme.raised : "transparent"
                    Rectangle {
                        visible: tabs.style === "underline"
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 2
                        color: tab.active ? Theme.accent : "transparent"
                    }
                    LFocusRing {
                        target: tab
                        radius_: Theme.radiusControl
                    }
                }
            }
        }
    }
}
