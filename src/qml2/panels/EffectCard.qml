import QtQuick
import QtQuick.Layouts

// Tarjeta de un efecto: título, interruptor, flechas de orden y restablecer.
LCard {
    id: card
    property string title: ""
    property string enabledKey: ""
    property bool reorderable: true
    property bool canMoveUp: false
    property bool canMoveDown: false
    default property alias body: bodyCol.data
    signal toggled(bool on)
    signal moveRequested(int delta)
    signal resetRequested

    implicitHeight: col.implicitHeight + 2 * Theme.s3
    Accessible.role: Accessible.Grouping
    Accessible.name: card.title

    ColumnLayout {
        id: col
        anchors.fill: parent
        anchors.margins: Theme.s3
        spacing: Theme.s3

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            LButton {
                visible: card.reorderable
                compact: true
                variant: "tertiary"
                iconPath: Icons.up
                iconSize: 14
                implicitWidth: 24
                enabled: card.canMoveUp
                accessibleName: qsTr("Move %1 up").arg(card.title)
                onClicked: card.moveRequested(-1)
            }
            LButton {
                visible: card.reorderable
                compact: true
                variant: "tertiary"
                iconPath: Icons.down
                iconSize: 14
                implicitWidth: 24
                enabled: card.canMoveDown
                accessibleName: qsTr("Move %1 down").arg(card.title)
                onClicked: card.moveRequested(1)
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: card.reorderable ? 4 : 0
                text: card.title
                color: card.active ? Theme.text : Theme.textSecondary
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            LButton {
                compact: true
                variant: "tertiary"
                iconPath: Icons.undo
                iconSize: 13
                implicitWidth: 26
                accessibleName: qsTr("Reset %1").arg(card.title)
                onClicked: card.resetRequested()
            }
            LSwitch {
                checked: card.active
                accessibleName: qsTr("Enable %1").arg(card.title)
                onToggled: card.toggled(checked)
            }
        }
        ColumnLayout {
            id: bodyCol
            Layout.fillWidth: true
            spacing: Theme.s3
            opacity: card.active ? 1 : 0.55
        }
    }
}
