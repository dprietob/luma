pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Desplegable con el estilo del sistema visual.
ComboBox {
    id: box
    property string accessibleName: ""
    implicitHeight: Theme.controlHeight
    focusPolicy: Qt.StrongFocus
    Accessible.name: accessibleName
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontBase

    contentItem: Text {
        leftPadding: 10
        rightPadding: box.indicator.width + 6
        text: box.displayText
        color: box.enabled ? Theme.text : Theme.textMuted
        font: box.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: LIcon {
        x: box.width - width - 10
        y: (box.height - height) / 2
        path: Icons.down
        size: 14
        color: Theme.textSecondary
    }
    background: Rectangle {
        radius: Theme.radiusButton
        color: box.hovered ? Theme.raisedHover : Theme.raised
        border.color: box.visualFocus ? Theme.focus : Theme.border
        border.width: box.visualFocus ? 2 : 1
    }
    delegate: ItemDelegate {
        id: d
        required property int index
        required property var modelData
        width: ListView.view ? ListView.view.width : 0
        height: 30
        highlighted: box.highlightedIndex === index
        contentItem: Text {
            text: box.textRole ? d.modelData[box.textRole] : d.modelData
            color: Theme.text
            font: box.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: Theme.radiusControl
            color: d.highlighted ? Theme.raised : "transparent"
        }
    }
    popup: Popup {
        y: box.height + 2
        width: Math.max(box.width, 160)
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 320)
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: box.popup.visible ? box.delegateModel : null
            currentIndex: box.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: Theme.radiusButton
            color: Theme.panel
            border.color: Theme.borderActive
        }
    }
}
