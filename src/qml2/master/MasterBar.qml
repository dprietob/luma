import QtQuick
import QtQuick.Layouts

// Barra inferior del master: fader en dB, medidor estéreo, sonoridad a corto
// plazo, reducción del limitador y salidas.
Rectangle {
    id: bar
    color: Theme.panel
    implicitHeight: 72

    Rectangle {
        width: parent.width
        height: 1
        color: Theme.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.s4
        anchors.rightMargin: Theme.s4
        spacing: Theme.s4

        Text {
            text: qsTr("MASTER")
            color: Theme.text
            font.pixelSize: Theme.fontSmall
            font.weight: Font.Bold
            font.letterSpacing: 0.8
        }

        Item {
            Layout.preferredWidth: 360
            Layout.fillHeight: true
            FaderItem {
                id: fader
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: 10
                height: 30
                orientation: Qt.Horizontal
                value: MasterBus.channelMasterVolume
                trackColor: Theme.border
                fillColor: Theme.accent
                thumbColor: Theme.text
                thumbBorderColor: Theme.bg
                fadeColor: Theme.fading
                focusColor: Theme.focus
                showFill: true
                activeFocusOnTab: true
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Master volume")
                onMoved: gain => ControlCommands.setMasterVolume(gain)
                onResetRequested: ControlCommands.setMasterVolume(1.0)
            }
            DbScaleLabels {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: fader.bottom
                anchors.topMargin: 2
                height: 14
                horizontal: true
                inset: 17
            }
        }

        ColumnLayout {
            spacing: 0
            Text {
                text: Fmt.gainDb(MasterBus.channelMasterVolume)
                color: Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontMid
                font.weight: Font.Bold
            }
            Text {
                text: "dB"
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 160
            spacing: 3
            MeterItem {
                Layout.fillWidth: true
                Layout.preferredHeight: 22
                orientation: Qt.Horizontal
                levelLeft: MasterBus.masterVuLeft
                levelRight: MasterBus.masterVuRight
                clipped: MasterBus.clipped
                trackColor: Theme.bg
                okColor: Theme.playing
                warnColor: Theme.paused
                clipColor: Theme.danger
                holdColor: Theme.text
                Accessible.role: Accessible.Indicator
                Accessible.name: qsTr("Master level")
                TapHandler {
                    onTapped: ControlCommands.resetClip(-1)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.s3
                Text {
                    text: qsTr("peak %1").arg(MasterBus.peakHoldDb > -90 ? Fmt.db(MasterBus.peakHoldDb) : "—")
                    color: MasterBus.clipped ? Theme.dangerText : Theme.textSecondary
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                }
                Item {
                    Layout.fillWidth: true
                }
                Text {
                    visible: MasterBus.clipped
                    text: qsTr("CLIP · click to clear")
                    color: Theme.dangerText
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.Bold
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 40
            color: Theme.border
        }

        ColumnLayout {
            spacing: 0
            Text {
                text: MasterBus.shortTermLufs > -69 ? Fmt.number(MasterBus.shortTermLufs, 1) : "—"
                color: Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontMid
                font.weight: Font.Bold
            }
            Text {
                text: qsTr("LUFS short-term")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }
        ColumnLayout {
            spacing: 0
            Text {
                text: MasterBus.limiterReductionDb > 0.05 ? "−" + Fmt.number(MasterBus.limiterReductionDb, 1) : "0,0".replace(",", Qt.locale().decimalPoint)
                color: MasterBus.limiterReductionDb > 3 ? Theme.pausedText : Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontMid
                font.weight: Font.Bold
            }
            Text {
                text: qsTr("limiter dB")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 40
            color: Theme.border
        }

        Column {
            spacing: 4
            LStatusChip {
                text: qsTr("MAIN · %1").arg(AudioDevices.mainOutput.length > 0 ? AudioDevices.mainOutput : qsTr("default"))
                dot: false
                tone: Theme.textSecondary
                width: Math.min(implicitWidth, 220)
            }
            LStatusChip {
                text: qsTr("%1 / PFL · %2").arg(AudioDevices.outputNames[1] || "AUX").arg(AudioDevices.outputs.length > 1 && AudioDevices.outputs[1].live ? AudioDevices.outputs[1].destination : qsTr("not connected"))
                dot: false
                tone: Theme.textSecondary
                width: Math.min(implicitWidth, 220)
            }
        }
    }
}
