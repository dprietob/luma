pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQml.Models

// Zona central: cabecera (canales visibles, densidad, modo edición) y la
// rejilla de tiras. En modo edición las tiras se reordenan arrastrándolas.
Item {
    id: area

    property bool editMode: false
    readonly property bool compact: AppSettings.compactStrips
    // Dos filas solo si caben dos tiras completas en altura.
    readonly property int minStripHeight: compact ? 470 : 600
    readonly property int rows: AudioEngine.gridMode && channelsView.height >= 2 * minStripHeight ? 2 : 1
    readonly property int gap: Theme.s3
    readonly property int stripWidth: compact ? 184 : 232
    readonly property int visibleCount: Math.max(0, Math.min(AudioEngine.channelCount, Math.floor((channelsView.width + gap) / (stripWidth + gap)) * rows))

    signal openPanel(int channelId, string tab)

    function ensureVisible(channelId) {
        for (let i = 0; i < visualModel.items.count; ++i) {
            if (channelsView.channelIdAt(i) === channelId) {
                channelsView.positionViewAtIndex(i, GridView.Contain);
                return;
            }
        }
    }

    Connections {
        target: ControlCommands
        function onSelectedChannelChanged() {
            area.ensureVisible(ControlCommands.selectedChannel);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.s3

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.s2

            Text {
                text: qsTr("Channels")
                color: Theme.text
                font.pixelSize: Theme.fontMid
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                text: "· " + qsTr("%1 of %2 visible").arg(Math.min(area.visibleCount, AudioEngine.channelCount)).arg(AudioEngine.channelCount)
                color: Theme.textSecondary
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            LSegmented {
                compact: true
                accessibleName: qsTr("Strip density")
                model: [qsTr("Normal"), qsTr("Compact")]
                currentIndex: area.compact ? 1 : 0
                onActivated: index => AppSettings.compactStrips = index === 1
            }
            LButton {
                compact: true
                iconPath: Icons.grid
                checkable: true
                checked: AudioEngine.gridMode
                accessibleName: qsTr("Two rows")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Two rows")
                onToggled: ControlCommands.setGridMode(checked)
            }
            LButton {
                compact: true
                iconPath: Icons.edit
                text: qsTr("Edit mode")
                checkable: true
                checked: area.editMode
                onToggled: area.editMode = checked
            }
        }

        Text {
            visible: area.editMode
            Layout.fillWidth: true
            text: qsTr("Drag the strips to reorder the channels. The order is saved with the project.")
            color: Theme.accentText
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }

        GridView {
            id: channelsView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            flow: GridView.FlowTopToBottom
            interactive: !area.editMode
            boundsBehavior: Flickable.StopAtBounds
            snapMode: GridView.SnapToRow
            cellWidth: area.stripWidth + area.gap
            cellHeight: Math.floor(height / area.rows)
            ScrollBar.horizontal: ScrollBar {
                policy: ScrollBar.AsNeeded
            }
            Component.onCompleted: applyPersistedOrder()

            function channelIdAt(i) {
                const m = visualModel.items.get(i).model;
                const ch = m.modelData !== undefined ? m.modelData : m;
                return ch.id;
            }
            function commitOrder() {
                const ids = [];
                for (let i = 0; i < visualModel.items.count; ++i)
                    ids.push(channelIdAt(i));
                ControlCommands.setChannelOrder(ids);
            }
            function applyPersistedOrder() {
                const order = AudioEngine.channelOrder();
                if (!order || order.length !== visualModel.items.count)
                    return;
                for (let target = 0; target < order.length; ++target) {
                    for (let i = target; i < visualModel.items.count; ++i) {
                        if (channelIdAt(i) === order[target]) {
                            if (i !== target)
                                visualModel.items.move(i, target);
                            break;
                        }
                    }
                }
            }

            model: DelegateModel {
                id: visualModel
                model: AudioEngine.channels
                onCountChanged: Qt.callLater(channelsView.applyPersistedOrder)

                delegate: Item {
                    id: slot
                    required property var modelData
                    readonly property int visualIndex: DelegateModel.itemsIndex
                    width: channelsView.cellWidth
                    height: channelsView.cellHeight

                    ChannelStrip {
                        id: strip
                        channel: slot.modelData
                        compact: area.compact
                        editMode: area.editMode
                        width: area.stripWidth
                        height: slot.height - area.gap
                        anchors.left: parent.left
                        anchors.top: parent.top
                        onOpenPanel: tab => area.openPanel(slot.modelData.id, tab)

                        Drag.active: dragOverlay.drag.active
                        Drag.source: slot
                        Drag.keys: ["channelReorder"]
                        Drag.hotSpot.x: width / 2
                        Drag.hotSpot.y: height / 2
                        states: State {
                            when: strip.Drag.active
                            ParentChange {
                                target: strip
                                parent: channelsView
                            }
                            AnchorChanges {
                                target: strip
                                anchors.left: undefined
                                anchors.top: undefined
                            }
                            PropertyChanges {
                                strip.z: 10
                                strip.opacity: 0.9
                            }
                        }
                    }

                    DropArea {
                        anchors.fill: parent
                        keys: ["channelReorder"]
                        onEntered: drag => {
                            const from = drag.source.visualIndex;
                            if (from !== slot.visualIndex)
                                visualModel.items.move(from, slot.visualIndex);
                        }
                    }

                    MouseArea {
                        id: dragOverlay
                        anchors.fill: parent
                        enabled: area.editMode
                        visible: area.editMode
                        cursorShape: Qt.SizeAllCursor
                        drag.target: strip
                        onReleased: channelsView.commitOrder()
                        Rectangle {
                            x: 0
                            width: area.stripWidth
                            height: parent.height - area.gap
                            radius: Theme.radiusCard + 2
                            color: "transparent"
                            border.color: Theme.accent
                            border.width: 1
                            opacity: 0.6
                            LIcon {
                                anchors.centerIn: parent
                                path: Icons.drag
                                size: 28
                                color: Theme.accent
                            }
                        }
                    }
                }
            }

            displaced: Transition {
                enabled: area.editMode
                NumberAnimation {
                    properties: "x,y"
                    duration: 150
                }
            }
        }
    }
}
