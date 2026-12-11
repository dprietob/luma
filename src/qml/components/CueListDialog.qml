import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Editor provisional de la lista de cues (la interfaz definitiva llega en la
// fase 4). Todos los cambios pasan por ControlCommands y se pueden deshacer.
Dialog {
    id: dialog
    modal: false
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: 900
    height: 560
    title: qsTr("Cue list")
    closePolicy: Popup.CloseOnEscape

    readonly property var actionNames: [qsTr("Play"), qsTr("Fade in"), qsTr("Fade to"), qsTr("Fade out"),
        qsTr("Stop"), qsTr("Pause"), qsTr("Preset"), qsTr("Flow"), qsTr("Stop all")]
    readonly property var continueNames: [qsTr("Wait for GO"), qsTr("Auto-continue"), qsTr("Auto-follow")]

    function channelNames() {
        const out = [];
        for (let i = 0; i < AudioEngine.channelCount; ++i)
            out.push((i + 1) + " · " + AudioEngine.channelAt(i).name);
        return out;
    }

    background: Rectangle {
        color: Theme.bgPanel
        border.color: Theme.borderBright
        border.width: 2
        radius: Theme.radiusXS
    }

    header: RowLayout {
        spacing: Theme.spacingM
        Text {
            Layout.leftMargin: Theme.spacingL
            Layout.topMargin: Theme.spacingM
            Layout.fillWidth: true
            text: dialog.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeMid
            font.bold: true
        }
        CButton {
            Layout.topMargin: Theme.spacingM
            symbol: qsTr("BACK")
            fontSmall: true
            enabled: CueList.standby > 0
            onClicked: ControlCommands.back()
        }
        CButton {
            Layout.topMargin: Theme.spacingM
            Layout.rightMargin: Theme.spacingL
            symbol: qsTr("GO")
            fontSmall: true
            enabled: CueList.standby < CueList.count
            onClicked: ControlCommands.go()
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.spacingS

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS
            Repeater {
                model: [[qsTr("Name"), 160], [qsTr("Action"), 110], [qsTr("Channel / preset"), 150],
                    [qsTr("Level dB"), 70], [qsTr("Time s"), 60], [qsTr("Wait s"), 60],
                    [qsTr("Then"), 120]]
                delegate: Text {
                    required property var modelData
                    Layout.preferredWidth: modelData[1]
                    text: modelData[0]
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.spacingXS
            model: CueList
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: row
                required property int index
                required property string cueId
                required property string name
                required property int action
                required property int channel
                required property int preset
                required property double targetDb
                required property double seconds
                required property double preWait
                required property int continueMode
                required property bool running

                width: ListView.view.width
                height: rowLayout.implicitHeight + Theme.spacingS
                radius: Theme.radiusXS
                color: row.index === CueList.standby ? Theme.bgHover : "transparent"
                border.color: row.running ? Theme.accent : "transparent"

                function update(key, value) {
                    const data = {};
                    data[key] = value;
                    ControlCommands.updateCue(row.cueId, data);
                }

                RowLayout {
                    id: rowLayout
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    spacing: Theme.spacingS

                    Item {
                        Layout.preferredWidth: 160
                        Layout.preferredHeight: 26

                        CTextField {
                            text: row.name
                            onEditingFinished: if (text !== row.name) row.update("name", text)
                        }
                    }
                    ComboBox {
                        Layout.preferredWidth: 110
                        model: dialog.actionNames
                        currentIndex: row.action
                        onActivated: index => row.update("action", index)
                    }
                    ComboBox {
                        Layout.preferredWidth: 150
                        // Preset para la acción de preset; canal para el resto.
                        model: row.action === 6 ? PresetManager.presets.map(p => p.name) : dialog.channelNames()
                        currentIndex: row.action === 6 ? row.preset : row.channel
                        enabled: row.action !== 7 && row.action !== 8
                        onActivated: index => row.update(row.action === 6 ? "preset" : "channel", index)
                    }
                    Item {
                        Layout.preferredWidth: 70
                        Layout.preferredHeight: 26

                        CTextField {
                            text: row.targetDb.toFixed(1)
                            enabled: row.action === 1 || row.action === 2
                            validator: DoubleValidator { bottom: -100; top: 6 }
                            onEditingFinished: row.update("targetDb", parseFloat(text.replace(",", ".")) || 0)
                        }
                    }
                    Item {
                        Layout.preferredWidth: 60
                        Layout.preferredHeight: 26

                        CTextField {
                            text: row.seconds.toFixed(1)
                            enabled: row.action >= 1 && row.action <= 3
                            validator: DoubleValidator { bottom: 0; top: 600 }
                            onEditingFinished: row.update("seconds", parseFloat(text.replace(",", ".")) || 0)
                        }
                    }
                    Item {
                        Layout.preferredWidth: 60
                        Layout.preferredHeight: 26

                        CTextField {
                            text: row.preWait.toFixed(1)
                            validator: DoubleValidator { bottom: 0; top: 3600 }
                            onEditingFinished: row.update("preWait", parseFloat(text.replace(",", ".")) || 0)
                        }
                    }
                    ComboBox {
                        Layout.preferredWidth: 120
                        model: dialog.continueNames
                        currentIndex: row.continueMode
                        onActivated: index => row.update("continueMode", index)
                    }
                    CButton {
                        symbol: "▲"
                        fontSmall: true
                        enabled: row.index > 0
                        onClicked: ControlCommands.moveCue(row.index, row.index - 1)
                    }
                    CButton {
                        symbol: "▼"
                        fontSmall: true
                        enabled: row.index < CueList.count - 1
                        onClicked: ControlCommands.moveCue(row.index, row.index + 1)
                    }
                    CButton {
                        symbol: "✕"
                        fontSmall: true
                        onClicked: ControlCommands.removeCue(row.cueId)
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                }
                TapHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onTapped: ControlCommands.setCueStandby(row.index)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            CButton {
                symbol: qsTr("Add cue")
                fontSmall: true
                onClicked: ControlCommands.addCue({ "channel": Math.max(0, ControlCommands.selectedChannel) })
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("Ctrl+click a cue to put it on standby.")
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
            }
        }
    }
}
