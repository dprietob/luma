import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

// Pestaña «Canal»: pista, salida, bucle, panorama y fundidos.
ColumnLayout {
    id: settings
    required property var channel
    spacing: Theme.s4

    LSectionTitle {
        text: qsTr("Track")
    }
    LCard {
        Layout.fillWidth: true
        implicitHeight: trackCol.implicitHeight + 2 * Theme.s3
        ColumnLayout {
            id: trackCol
            anchors.fill: parent
            anchors.margins: Theme.s3
            spacing: Theme.s2
            Text {
                Layout.fillWidth: true
                text: settings.channel.hasTrack ? Fmt.fileName(settings.channel.filePath) : qsTr("No track")
                color: settings.channel.hasTrack ? Theme.text : Theme.textSecondary
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
            Text {
                Layout.fillWidth: true
                visible: settings.channel.hasTrack
                text: {
                    const parts = [Fmt.time(settings.channel.timeline.durationSeconds, false)];
                    if (settings.channel.loudnessLufs > -69.9)
                        parts.push(qsTr("%1 LUFS").arg(Fmt.number(settings.channel.loudnessLufs, 1)));
                    return parts.join(" · ");
                }
                color: Theme.textSecondary
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                spacing: Theme.s2
                enabled: !ControlCommands.showMode
                LButton {
                    compact: true
                    text: settings.channel.hasTrack ? qsTr("Change…") : qsTr("Choose file")
                    onClicked: fileDialog.open()
                }
                LButton {
                    compact: true
                    variant: "tertiary"
                    visible: settings.channel.hasTrack
                    text: qsTr("Unbind")
                    onClicked: ControlCommands.unbindChannel(settings.channel.id)
                }
            }
        }
    }

    LSectionTitle {
        text: qsTr("Output")
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: !ControlCommands.showMode
        label: qsTr("Output")
        hint: {
            const info = AudioDevices.outputs[settings.channel.output];
            return info ? (info.live || info.bus === 0 ? info.destination : qsTr("No destination now: plays through MAIN.")) : "";
        }
        LComboBox {
            implicitWidth: 150
            accessibleName: qsTr("Channel output")
            model: AudioDevices.outputs.map(o => o.live ? o.name : qsTr("%1 (→ MAIN)").arg(o.name))
            currentIndex: settings.channel.output
            onActivated: i => ControlCommands.setOutput(settings.channel.id, i)
        }
    }
    FieldRow {
        Layout.fillWidth: true
        label: qsTr("Loop")
        LSwitch {
            checked: settings.channel.loop
            accessibleName: qsTr("Loop")
            onToggled: ControlCommands.setLoop(settings.channel.id, checked)
        }
    }
    LSlider {
        Layout.fillWidth: true
        label: qsTr("Pan")
        from: -1
        to: 1
        stepSize: 0.01
        defaultValue: 0
        value: settings.channel.pan
        format: v => Math.abs(v) < 0.005 ? qsTr("Center") : (v < 0 ? qsTr("L %1").arg(Math.round(-v * 100)) : qsTr("R %1").arg(Math.round(v * 100)))
        onMoved: v => ControlCommands.setPan(settings.channel.id, v)
    }

    LSectionTitle {
        text: qsTr("Fades")
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: !ControlCommands.showMode
        label: qsTr("Duration")
        LNumberField {
            value: settings.channel.fadeSeconds
            decimals: 0
            minimum: 0
            maximum: 60
            unit: "s"
            accessibleName: qsTr("Fade duration in seconds")
            onCommitted: v => ControlCommands.setFadeSeconds(settings.channel.id, Math.round(v))
        }
    }
    FadeCurvePicker {
        Layout.fillWidth: true
        enabled: !ControlCommands.showMode
        mode: settings.channel.fadeMode
        onSelected: mode => ControlCommands.setFadeMode(settings.channel.id, mode)
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: !ControlCommands.showMode
        label: qsTr("Fade in to")
        hint: qsTr("Level the fade in reaches.")
        LNumberField {
            value: DbScale.gainToDb(settings.channel.fadeMax)
            decimals: 1
            minimum: -96
            maximum: 0
            unit: "dB"
            accessibleName: qsTr("Fade in target in dB")
            onCommitted: v => ControlCommands.setFadeMax(settings.channel.id, DbScale.dbToGain(v))
        }
    }
    FieldRow {
        Layout.fillWidth: true
        enabled: !ControlCommands.showMode
        label: qsTr("Fade out to")
        hint: qsTr("At −∞ the channel stops when the fade ends.")
        LNumberField {
            value: Math.max(-96, DbScale.gainToDb(settings.channel.fadeMin))
            decimals: 1
            minimum: -96
            maximum: 0
            unit: "dB"
            accessibleName: qsTr("Fade out target in dB")
            onCommitted: v => ControlCommands.setFadeMin(settings.channel.id, v <= -96 ? 0 : DbScale.dbToGain(v))
        }
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Bind file to channel %1").arg(settings.channel.name)
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: ControlCommands.bindTrackUrl(settings.channel.id, selectedFile)
    }
}
