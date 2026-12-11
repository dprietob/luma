import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

Rectangle {
    id: strip
    color: Theme.bgSubPanel
    border.color: Theme.borderSubtle
    border.width: 1
    implicitWidth: content.implicitWidth + 2 * (Theme.spacingS + border.width)
    // Atenuada sin pista; un poco menos si no se oye (mute o solo de otro canal).
    opacity: !strip.channel.hasTrack ? 0.3 : (strip.channel.audible ? 1 : 0.6)

    required property var channel
    readonly property bool flowActive: FlowManager.activeChannels.indexOf(strip.channel.id) >= 0

    SequentialAnimation {
        running: strip.flowActive
        loops: Animation.Infinite
        onStopped: strip.border.color = Theme.borderSubtle
        ColorAnimation {
            target: strip
            property: "border.color"
            from: Theme.borderSubtle
            to: Theme.accent
            duration: 500
        }
        ColorAnimation {
            target: strip
            property: "border.color"
            from: Theme.accent
            to: Theme.borderSubtle
            duration: 500
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: contextMenu.popup()
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: Theme.spacingS
        spacing: Theme.spacingS

        Rectangle {
            id: group
            color: strip.channel.color
            Layout.fillWidth: true
            Layout.bottomMargin: Theme.spacingS
            height: 4

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: colorDialog.open()
            }
        }

        RowLayout {
            spacing: Theme.spacingL

            Item {
                id: nameBox
                Layout.preferredHeight: 25
                Layout.fillWidth: true
                property bool editing: false

                Text {
                    anchors.fill: parent
                    visible: !nameBox.editing
                    text: strip.channel.name
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight

                    TapHandler {
                        onDoubleTapped: nameBox.editing = true
                    }
                }

                CTextField {
                    id: nameField
                    visible: nameBox.editing
                    onAccepted: commit()
                    onActiveFocusChanged: if (!activeFocus && nameBox.editing)
                        commit()

                    function commit() {
                        const trimmed = text.trim();
                        if (trimmed.length > 0)
                            ControlCommands.setChannelName(strip.channel.id, trimmed);
                        nameBox.editing = false;
                    }
                }

                onEditingChanged: {
                    if (!editing)
                        return;
                    nameField.text = strip.channel.name;
                    nameField.selectAll();
                    nameField.forceActiveFocus();
                }
            }

            ChannelIndicator {
                loadState: strip.channel.loadState
                loadProgress: strip.channel.loadProgress
                trackName: strip.channel.filePath
            }
        }

        PanDial {
            value: strip.channel.pan
            onMoved: ControlCommands.setPan(strip.channel.id, value)
            onResetRequested: ControlCommands.setPan(strip.channel.id, 0.0)
        }

        HSeparator {}

        VFader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: Theme.spacingM
            Layout.bottomMargin: Theme.spacingM
            value: strip.channel.volume
            vuLeft: strip.channel.vuLeft
            vuRight: strip.channel.vuRight
            rangeHandles: true
            rangeMax: strip.channel.fadeMax
            rangeMin: strip.channel.fadeMin
            // Mover el fader interrumpe el fundido en curso (lo hace AudioChannel).
            onMoved: value => ControlCommands.setVolume(strip.channel.id, value)
            onResetRequested: ControlCommands.setVolume(strip.channel.id, 1.0)
            onRangeMaxMoved: value => ControlCommands.setFadeMax(strip.channel.id, value)
            onRangeMinMoved: value => ControlCommands.setFadeMin(strip.channel.id, value)
        }

        // Nivel del fader en dB y pico retenido en dBFS; el pico se pone en
        // rojo al llegar a 0 dBFS y un clic lo borra.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spacingS
            Layout.rightMargin: Theme.spacingS
            spacing: Theme.spacingXS

            Text {
                Layout.fillWidth: true
                text: strip.channel.volume > 0 ? strip.channel.volumeDb.toFixed(1) : "−∞"
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
            }
            Text {
                text: strip.channel.peakHoldDb > -90 ? strip.channel.peakHoldDb.toFixed(1) : "—"
                color: strip.channel.clipped ? Theme.trackError : Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
                TapHandler {
                    onTapped: ControlCommands.resetClip(strip.channel.id)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spacingS
            Layout.rightMargin: Theme.spacingS
            spacing: Theme.spacingXS

            CButton {
                Layout.fillWidth: true
                symbol: "M"
                fontSmall: true
                checkable: true
                checked: strip.channel.muted
                onToggled: ControlCommands.mute(strip.channel.id, checked)
            }
            CButton {
                Layout.fillWidth: true
                symbol: "S"
                fontSmall: true
                checkable: true
                checked: strip.channel.solo
                onToggled: ControlCommands.solo(strip.channel.id, checked)
            }
            CButton {
                Layout.fillWidth: true
                symbol: "PFL"
                fontSmall: true
                checkable: true
                checked: strip.channel.pfl
                onToggled: ControlCommands.pfl(strip.channel.id, checked)
            }
        }

        HSeparator {}

        FadeButtons {
            // Los fundidos los ejecuta el motor de audio; la tira solo los lanza.
            isFadingIn: strip.channel.fadeState === 1
            isFadingOut: strip.channel.fadeState === 2
            fadeSeconds: strip.channel.fadeSeconds
            fadeMode: strip.channel.fadeMode
            onFadeInRequested: {
                if (strip.channel.fadeState === 1)
                    ControlCommands.cancelFade(strip.channel.id);
                else
                    ControlCommands.fadeIn(strip.channel.id);
            }
            onFadeOutRequested: {
                if (strip.channel.fadeState === 2)
                    ControlCommands.cancelFade(strip.channel.id);
                else
                    ControlCommands.fadeOut(strip.channel.id);
            }
            onFadeSecondsEdited: seconds => ControlCommands.setFadeSeconds(strip.channel.id, seconds)
            onFadeModeSelected: mode => ControlCommands.setFadeMode(strip.channel.id, mode)
        }

        HSeparator {}

        CButton {
            id: auxButton
            symbol: "AUX"
            fontSmall: true
            fullWidth: true
            checkable: true
            checked: strip.channel.aux
            onToggled: ControlCommands.setAux(strip.channel.id, checked)
            Layout.leftMargin: Theme.spacingS
            Layout.rightMargin: Theme.spacingS
        }

        EffectButtons {
            fxActive: strip.channel.effects.anyEnabled
            eqActive: strip.channel.effects.eqEnabled
            onFxRequested: fxDialog.open()
            onEqRequested: eqDialog.open()
        }

        CButton {
            id: repeatButton
            iconName: "repeat"
            fontSmall: true
            fullWidth: true
            checkable: true
            checked: strip.channel.loop
            onToggled: ControlCommands.setLoop(strip.channel.id, checked)
            Layout.leftMargin: Theme.spacingS
            Layout.rightMargin: Theme.spacingS
        }

        HSeparator {}

        TransportButtons {
            isPlaying: strip.channel.isPlaying
            isPaused: strip.channel.isPaused
            onPlayPauseRequested: ControlCommands.togglePlay(strip.channel.id)
            onStopRequested: ControlCommands.stop(strip.channel.id)
        }

        ChannelProgress {
            channel: strip.channel
            onClicked: progressDialog.open()
        }
    }

    DropArea {
        id: trackDrop
        anchors.fill: parent
        keys: ["trackFile"]
        onDropped: drop => {
            if (drop.source && drop.source.filePath !== undefined)
                ControlCommands.bindTrack(strip.channel.id, drop.source.filePath);
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.color: Theme.accent
        border.width: 2
        visible: trackDrop.containsDrag
    }

    ColorDialog {
        id: colorDialog
        title: qsTr("Channel %1 color").arg(strip.channel.name)
        selectedColor: strip.channel.color
        onAccepted: ControlCommands.setChannelColor(strip.channel.id, colorDialog.selectedColor)
    }

    FxDialog {
        id: fxDialog
        effects: strip.channel.effects
        channelId: strip.channel.id
        channelName: strip.channel.name
    }

    EqDialog {
        id: eqDialog
        effects: strip.channel.effects
        channelId: strip.channel.id
        channelName: strip.channel.name
    }

    ProgressDialog {
        id: progressDialog
        channel: strip.channel
        channelName: strip.channel.name
    }

    FileDialog {
        id: trackDialog
        title: qsTr("Bind file to channel %1").arg(strip.channel.name)
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: ControlCommands.bindTrackUrl(strip.channel.id, selectedFile)
    }

    CMenu {
        id: contextMenu
        CMenuItem {
            text: qsTr("Bind track…")
            onTriggered: trackDialog.open()
        }
        CMenuItem {
            text: qsTr("Unbind channel")
            enabled: strip.channel.hasTrack
            onTriggered: ControlCommands.unbindChannel(strip.channel.id)
        }
        HSeparator {}
        CMenuItem {
            text: qsTr("Set color…")
            onTriggered: colorDialog.open()
        }
        CMenuItem {
            text: qsTr("Reset color")
            onTriggered: ControlCommands.resetChannelColor(strip.channel.id)
        }
    }
}
