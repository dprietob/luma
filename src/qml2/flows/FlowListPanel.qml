pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Lista de flows de la columna izquierda: ejecutar, parar, editar y borrar.
Item {
    id: panel
    signal editRequested(string flowId)

    function createFlow() {
        if (ControlCommands.showMode)
            return;
        panel.editRequested(ControlCommands.createFlow());
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.s2

        RowLayout {
            Layout.fillWidth: true
            LSectionTitle {
                Layout.fillWidth: true
                text: qsTr("%n flow(s)", "", FlowManager.flows.length)
            }
            LButton {
                compact: true
                iconPath: Icons.plus
                text: qsTr("Flow")
                enabled: !ControlCommands.showMode
                accessibleName: qsTr("New flow")
                onClicked: panel.createFlow()
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: FlowManager.flows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            Column {
                anchors.centerIn: parent
                width: parent.width - 32
                spacing: Theme.s2
                visible: list.count === 0
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No flows yet.")
                    color: Theme.text
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("A flow chains channels: when one starts or ends, the next one plays or fades in.")
                    color: Theme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }

            delegate: Rectangle {
                id: item
                required property var modelData
                readonly property bool isRunning: FlowManager.running && FlowManager.runningFlowId === modelData.id
                width: ListView.view.width
                height: 54
                radius: Theme.radiusButton
                color: hover.hovered ? Theme.raised : "transparent"
                border.color: isRunning ? Theme.playing : "transparent"
                HoverHandler {
                    id: hover
                }
                TapHandler {
                    onDoubleTapped: if (!item.isRunning && !ControlCommands.showMode)
                        panel.editRequested(item.modelData.id)
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.s2
                    anchors.rightMargin: 4
                    spacing: Theme.s2
                    LIcon {
                        path: Icons.flow
                        size: 16
                        color: item.isRunning ? Theme.playingText : Theme.textSecondary
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: item.modelData.name
                            color: Theme.text
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: (item.isRunning ? qsTr("Running") + " · " : "") + (PresetManager.presetName(item.modelData.preset) || qsTr("P%1").arg(item.modelData.preset + 1))
                            color: item.isRunning ? Theme.playingText : Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    LButton {
                        compact: true
                        variant: item.isRunning ? "danger" : "secondary"
                        iconPath: item.isRunning ? Icons.stop : Icons.play
                        iconSize: 12
                        accessibleName: item.isRunning ? qsTr("Stop flow") : qsTr("Run flow")
                        enabled: item.isRunning || !FlowManager.running
                        onClicked: item.isRunning ? ControlCommands.stopFlow() : ControlCommands.runFlow(item.modelData.id)
                    }
                    LButton {
                        compact: true
                        variant: "tertiary"
                        iconPath: Icons.list
                        iconSize: 14
                        implicitWidth: 28
                        accessibleName: qsTr("Flow options")
                        enabled: !item.isRunning && !ControlCommands.showMode
                        onClicked: menu.popup()
                        LMenu {
                            id: menu
                            LMenuItem {
                                text: qsTr("Edit")
                                onTriggered: panel.editRequested(item.modelData.id)
                            }
                            LMenuItem {
                                text: qsTr("Delete")
                                danger: true
                                onTriggered: {
                                    deleteDialog.pendingId = item.modelData.id;
                                    deleteDialog.pendingName = item.modelData.name;
                                    deleteDialog.open();
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    LDialog {
        id: deleteDialog
        property string pendingId: ""
        property string pendingName: ""
        title: qsTr("Delete flow")
        message: qsTr("Delete the flow “%1”?").arg(pendingName)
        acceptText: qsTr("Delete")
        dangerous: true
        onAccepted: ControlCommands.removeFlow(pendingId)
    }
}
