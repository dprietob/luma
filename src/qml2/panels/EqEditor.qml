pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Ecualizador gráfico: una banda vertical por frecuencia (doble clic = 0 dB).
ColumnLayout {
    id: eq
    property var effects: null
    property int channelId: -1
    spacing: Theme.s3

    function setBand(band, db) {
        if (eq.channelId >= 0)
            ControlCommands.setEqBand(eq.channelId, band, db);
        else
            eq.effects.setEqBandGain(band, db); // borrador del nodo de flow
    }

    RowLayout {
        Layout.fillWidth: true
        LSwitch {
            Layout.fillWidth: true
            text: qsTr("Equalizer")
            checked: eq.effects ? eq.effects.eqEnabled : false
            onToggled: {
                if (eq.channelId >= 0)
                    ControlCommands.setEffect(eq.channelId, "eqEnabled", checked);
                else
                    eq.effects.eqEnabled = checked; // borrador del nodo de flow
            }
        }
        LButton {
            compact: true
            variant: "tertiary"
            text: qsTr("Flat")
            onClicked: {
                if (eq.channelId >= 0)
                    ControlCommands.resetEffect(eq.channelId, "eq");
                else
                    eq.effects.resetEq(); // borrador del nodo de flow
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 230
        spacing: 2
        opacity: eq.effects && eq.effects.eqEnabled ? 1 : 0.55

        Repeater {
            model: eq.effects ? eq.effects.eqBandLabels : []
            delegate: ColumnLayout {
                id: band
                required property int index
                required property string modelData
                readonly property real gain: eq.effects ? eq.effects.eqBands[index] : 0
                readonly property real maxGain: eq.effects ? eq.effects.eqGainMax : 12
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: (band.gain > 0 ? "+" : "") + Fmt.number(band.gain, 0)
                    color: Math.abs(band.gain) > 0.01 ? Theme.accentText : Theme.textSecondary
                    font.family: Theme.monoFamily
                    font.pixelSize: 11
                }
                Slider {
                    id: slider
                    Layout.fillHeight: true
                    Layout.alignment: Qt.AlignHCenter
                    orientation: Qt.Vertical
                    from: -band.maxGain
                    to: band.maxGain
                    stepSize: 0.5
                    value: band.gain
                    focusPolicy: Qt.StrongFocus
                    Accessible.name: qsTr("%1 band").arg(band.modelData)
                    onMoved: eq.setBand(band.index, slider.value)
                    background: Rectangle {
                        x: slider.leftPadding + slider.availableWidth / 2 - width / 2
                        y: slider.topPadding
                        width: 4
                        height: slider.availableHeight
                        radius: 2
                        color: Theme.border
                        Rectangle {
                            width: parent.width
                            y: Math.min(parent.height / 2, slider.visualPosition * parent.height)
                            height: Math.abs(slider.visualPosition * parent.height - parent.height / 2)
                            color: Theme.accent
                            radius: 2
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height / 2
                            width: 10
                            height: 1
                            color: Theme.borderActive
                        }
                    }
                    handle: Rectangle {
                        x: slider.leftPadding + slider.availableWidth / 2 - width / 2
                        y: slider.topPadding + slider.visualPosition * (slider.availableHeight - height)
                        width: 16
                        height: 10
                        radius: 3
                        color: Theme.text
                        border.color: slider.visualFocus ? Theme.focus : Theme.bg
                        border.width: 2
                    }
                    TapHandler {
                        onDoubleTapped: eq.setBand(band.index, 0)
                    }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: band.modelData
                    color: Theme.textSecondary
                    font.pixelSize: 10
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Gain in dB · double-click a band to return it to 0")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }
}
