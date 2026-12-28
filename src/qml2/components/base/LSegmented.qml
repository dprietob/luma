pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Selector segmentado: una opción activa entre varias (Normal / Compacta,
// tipo de disparador…). model = lista de textos; activated(index).
Rectangle {
    id: seg
    property var model: []
    property int currentIndex: 0
    property bool compact: false
    property string accessibleName: ""
    signal activated(int index)

    implicitHeight: (compact ? 26 : 30) + 6
    implicitWidth: row.implicitWidth + 6
    radius: Theme.radiusButton
    color: Theme.bg
    border.color: Theme.border
    Accessible.role: Accessible.PageTabList
    Accessible.name: accessibleName

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
        Repeater {
            model: seg.model
            delegate: Button {
                id: opt
                required property int index
                required property var modelData
                readonly property bool active: index === seg.currentIndex
                height: seg.compact ? 26 : 30
                leftPadding: 10
                rightPadding: 10
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: String(modelData)
                Accessible.checked: active
                onClicked: seg.activated(index)
                contentItem: Text {
                    text: String(opt.modelData)
                    color: opt.active ? Theme.text : (opt.hovered ? Theme.text : Theme.textSecondary)
                    font.family: Theme.fontFamily
                    font.pixelSize: seg.compact ? Theme.fontSmall : 12
                    font.weight: opt.active ? Font.DemiBold : Font.Normal
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: Theme.radiusControl
                    color: opt.active ? Theme.raised : "transparent"
                    LFocusRing {
                        target: opt
                        radius_: Theme.radiusControl
                    }
                }
            }
        }
    }
}
