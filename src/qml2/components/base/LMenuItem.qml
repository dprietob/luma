import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: item
    property bool danger: false
    implicitHeight: 32
    leftPadding: 10
    rightPadding: 10
    contentItem: Text {
        text: item.text
        color: !item.enabled ? Theme.textMuted : (item.danger ? Theme.dangerText : Theme.text)
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBase
        verticalAlignment: Text.AlignVCenter
        leftPadding: item.checkable ? 20 : 0
        elide: Text.ElideRight
        LIcon {
            visible: item.checkable && item.checked
            anchors.verticalCenter: parent.verticalCenter
            path: Icons.check
            size: 14
            color: Theme.accentText
        }
    }
    indicator: null
    background: Rectangle {
        radius: Theme.radiusControl
        color: item.highlighted ? Theme.raised : "transparent"
    }
}
