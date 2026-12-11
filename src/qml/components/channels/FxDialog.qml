import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Popup {
    id: fxDialog
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    padding: Theme.spacingL
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property ChannelEffects effects: null
    // Canal de la mezcla (los cambios pasan por ControlCommands y se pueden
    // deshacer) o −1 si se edita la configuración de un nodo de flow.
    property int channelId: -1

    function setFx(name, value) {
        if (fxDialog.channelId >= 0)
            ControlCommands.setEffect(fxDialog.channelId, name, value);
        else
            fxDialog.effects[name] = value; // borrador del nodo de flow
    }
    function resetFx(which) {
        if (fxDialog.channelId >= 0)
            ControlCommands.resetEffect(fxDialog.channelId, which);
        else
            fxDialog.effects["reset" + which.charAt(0).toUpperCase() + which.slice(1)](); // borrador del nodo de flow
    }
    property string channelName: ""

    readonly property int sliderHeight: 200

    background: Rectangle {
        color: Theme.bgPanel
        border.color: Theme.borderBright
        border.width: 2
        radius: Theme.radiusXS
    }

    contentItem: ColumnLayout {
        spacing: Theme.spacingL

        Text {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            text: qsTr("Effects — %1").arg(fxDialog.channelName)
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeMid
            font.bold: true
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacingL
                EffectHead {
                    title: qsTr("Reverb")
                    active: fxDialog.effects && fxDialog.effects.reverbEnabled
                    onToggled: on => fxDialog.setFx("reverbEnabled", on)
                    onResetRequested: fxDialog.resetFx("reverb")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 0
                    ParamSlider {
                        label: qsTr("Room")
                        value: fxDialog.effects ? fxDialog.effects.reverbRoomSize : 0
                        onMoved: v => fxDialog.setFx("reverbRoomSize", v)
                    }
                    ParamSlider {
                        label: qsTr("Damping")
                        value: fxDialog.effects ? fxDialog.effects.reverbDamping : 0
                        onMoved: v => fxDialog.setFx("reverbDamping", v)
                    }
                    ParamSlider {
                        label: qsTr("Mix")
                        value: fxDialog.effects ? fxDialog.effects.reverbMix : 0
                        onMoved: v => fxDialog.setFx("reverbMix", v)
                    }
                }
            }

            VSeparator {}

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacingL
                EffectHead {
                    title: qsTr("Delay")
                    active: fxDialog.effects && fxDialog.effects.delayEnabled
                    onToggled: on => fxDialog.setFx("delayEnabled", on)
                    onResetRequested: fxDialog.resetFx("delay")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 0
                    ParamSlider {
                        label: qsTr("Time")
                        from: 0
                        to: 1000
                        step: 1
                        decimals: 0
                        suffix: " ms"
                        value: fxDialog.effects ? fxDialog.effects.delayTime : 0
                        onMoved: v => fxDialog.setFx("delayTime", v)
                    }
                    ParamSlider {
                        label: qsTr("Feedback")
                        from: 0
                        to: 0.95
                        value: fxDialog.effects ? fxDialog.effects.delayFeedback : 0
                        onMoved: v => fxDialog.setFx("delayFeedback", v)
                    }
                    ParamSlider {
                        label: qsTr("Mix")
                        value: fxDialog.effects ? fxDialog.effects.delayMix : 0
                        onMoved: v => fxDialog.setFx("delayMix", v)
                    }
                }
            }

            VSeparator {}

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacingL
                EffectHead {
                    title: qsTr("Distortion")
                    active: fxDialog.effects && fxDialog.effects.distortionEnabled
                    onToggled: on => fxDialog.setFx("distortionEnabled", on)
                    onResetRequested: fxDialog.resetFx("distortion")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 0
                    ParamSlider {
                        label: qsTr("Drive")
                        from: 1
                        to: 50
                        step: 0.1
                        decimals: 1
                        value: fxDialog.effects ? fxDialog.effects.distortionDrive : 1
                        onMoved: v => fxDialog.setFx("distortionDrive", v)
                    }
                    ParamSlider {
                        label: qsTr("Mix")
                        value: fxDialog.effects ? fxDialog.effects.distortionMix : 0
                        onMoved: v => fxDialog.setFx("distortionMix", v)
                    }
                }
            }

            VSeparator {}

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacingL
                EffectHead {
                    title: qsTr("Pitch")
                    active: fxDialog.effects && fxDialog.effects.pitchEnabled
                    onToggled: on => fxDialog.setFx("pitchEnabled", on)
                    onResetRequested: fxDialog.resetFx("pitch")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 0
                    ParamSlider {
                        label: qsTr("Semitones")
                        from: -12
                        to: 12
                        step: 1
                        decimals: 0
                        suffix: " st"
                        value: fxDialog.effects ? fxDialog.effects.pitchSemitones : 0
                        onMoved: v => fxDialog.setFx("pitchSemitones", v)
                    }
                }
            }

            VSeparator {}

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacingL
                EffectHead {
                    title: qsTr("Speed")
                    active: fxDialog.effects && fxDialog.effects.speedEnabled
                    onToggled: on => fxDialog.setFx("speedEnabled", on)
                    onResetRequested: fxDialog.resetFx("speed")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 0
                    ParamSlider {
                        label: qsTr("Tempo")
                        from: 0.5
                        to: 2.0
                        step: 0.01
                        suffix: "x"
                        value: fxDialog.effects ? fxDialog.effects.speedTempo : 1
                        onMoved: v => fxDialog.setFx("speedTempo", v)
                    }
                }
            }
        }
    }

    component EffectHead: ColumnLayout {
        id: head
        Layout.alignment: Qt.AlignHCenter
        spacing: Theme.spacingM

        property string title: ""
        property bool active: false
        signal toggled(bool on)
        signal resetRequested

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: head.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeBase
            font.bold: true
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: Theme.spacingS
            CButton {
                symbol: head.active ? "ON" : "OFF"
                checkable: true
                checked: head.active
                onToggled: head.toggled(checked)
            }
            CButton {
                iconName: "reset"
                onClicked: head.resetRequested()
            }
        }
    }

    component ParamSlider: ColumnLayout {
        id: ps
        Layout.alignment: Qt.AlignTop
        Layout.preferredWidth: 40
        spacing: Theme.spacingXS

        property string label: ""
        property real from: 0
        property real to: 1
        property real step: 0.01
        property int decimals: 2
        property string suffix: ""
        property real value: 0
        signal moved(real value)

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: ps.value.toFixed(ps.decimals) + ps.suffix
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideRight
        }

        VSlider {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: fxDialog.sliderHeight
            showMarks: false
            from: ps.from
            to: ps.to
            stepSize: ps.step
            value: ps.value
            onMoved: ps.moved(value)
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 46
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: ps.label
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
        }
    }
}
