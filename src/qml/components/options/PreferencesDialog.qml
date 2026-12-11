import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Popup {
    id: preferencesDialog
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: 520
    padding: Theme.spacingL
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string capturingId: ""

    onClosed: {
        preferencesDialog.capturingId = "";
        AppSettings.capturing = false;
    }

    background: Rectangle {
        color: Theme.bgPanel
        border.color: Theme.borderBright
        border.width: 2
        radius: Theme.radiusXS
    }

    contentItem: ColumnLayout {
        spacing: Theme.spacingL

        Text {
            text: qsTr("Preferences")
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeMid
            font.bold: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                text: qsTr("Open the last project on startup")
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBase
                wrapMode: Text.WordWrap
            }

            CButton {
                symbol: AppSettings.openLastOnStartup ? "ON" : "OFF"
                checkable: true
                checked: AppSettings.openLastOnStartup
                Layout.preferredWidth: 60
                onToggled: AppSettings.openLastOnStartup = checked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Language")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Applied after restart.")
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    wrapMode: Text.WordWrap
                }
            }

            CButton {
                id: languageButton
                Layout.preferredWidth: 140
                symbol: {
                    const list = AppSettings.availableLanguages();
                    for (var i = 0; i < list.length; ++i)
                        if (list[i].code === AppSettings.language)
                            return list[i].name;
                    return AppSettings.language;
                }
                onClicked: languageMenu.open()

                CMenu {
                    id: languageMenu
                    Repeater {
                        model: AppSettings.availableLanguages()
                        delegate: CMenuItem {
                            required property var modelData
                            text: modelData.name
                            onTriggered: AppSettings.language = modelData.code
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                text: qsTr("Audio cache size")
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBase
            }

            Item {
                Layout.preferredWidth: 80
                Layout.preferredHeight: 28

                CTextField {
                    id: cacheField
                    text: "" + AppSettings.audioCacheMB
                    validator: IntValidator {
                        bottom: 0
                        top: 65536
                    }
                    inputMethodHints: Qt.ImhDigitsOnly
                    onEditingFinished: AppSettings.audioCacheMB = parseInt(text) || 0
                }
            }

            Text {
                text: "MB"
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBase
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Pan law")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Constant power keeps the level when panning. Balance is how Luma 1.0 panned.")
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    wrapMode: Text.WordWrap
                }
            }

            CButton {
                symbol: qsTr("Constant power")
                fontSmall: true
                highlighted: AppSettings.panLaw === 0
                onClicked: AppSettings.panLaw = 0
            }

            CButton {
                symbol: qsTr("Balance (1.0)")
                fontSmall: true
                highlighted: AppSettings.panLaw === 1
                onClicked: AppSettings.panLaw = 1
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Preset crossfade")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Channels that change track fade out over this time; the ones that keep their track glide to the new volume. Saved with the project.")
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    wrapMode: Text.WordWrap
                }
            }

            Item {
                Layout.preferredWidth: 80
                Layout.preferredHeight: 28

                CTextField {
                    text: PresetManager.crossfadeSeconds.toLocaleString(Qt.locale(), "f", 1)
                    validator: DoubleValidator {
                        bottom: 0
                        top: 10
                        decimals: 1
                        notation: DoubleValidator.StandardNotation
                    }
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    onEditingFinished: {
                        let value = 0;
                        try {
                            value = Number.fromLocaleString(Qt.locale(), text);
                        } catch (e) {
                            value = parseFloat(text.replace(",", ".")) || 0;
                        }
                        ControlCommands.setPresetCrossfade(value);
                        text = PresetManager.crossfadeSeconds.toLocaleString(Qt.locale(), "f", 1);
                    }
                }
            }

            Text {
                text: qsTr("s")
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBase
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingM

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Rewarm current project cache")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Decodes all project tracks into memory now.")
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    wrapMode: Text.WordWrap
                }
            }

            BusyIndicator {
                Layout.preferredWidth: 26
                Layout.preferredHeight: 26
                running: AudioEngine.warming
                visible: AudioEngine.warming
            }

            CButton {
                symbol: AudioEngine.warming ? qsTr("Warming...") : qsTr("Rewarm")
                Layout.preferredWidth: 100
                enabled: TrackLibrary.count > 0 && !AudioEngine.warming
                onClicked: AudioEngine.warmTrackCache()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderMid
        }

        Text {
            text: qsTr("Keyboard shortcuts")
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeBase
            font.bold: true
        }

        ListView {
            id: shortcutsView
            Layout.fillWidth: true
            Layout.preferredHeight: 240
            clip: true
            spacing: Theme.spacingXS
            model: AppSettings.shortcutList()
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            delegate: RowLayout {
                required property var modelData
                width: ListView.view.width
                spacing: Theme.spacingM

                Text {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    text: modelData.label
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                    elide: Text.ElideRight
                }

                Rectangle {
                    id: keyBtn
                    Layout.preferredWidth: 150
                    Layout.preferredHeight: 28
                    radius: Theme.radiusXS
                    readonly property bool active: preferencesDialog.capturingId === modelData.id
                    color: keyBtn.active ? Theme.accent : (capMouse.containsMouse ? Theme.bgHover : Theme.bgControl)
                    border.color: keyBtn.active ? Theme.accent : Theme.borderSubtle
                    border.width: 1
                    focus: keyBtn.active

                    Text {
                        anchors.fill: parent
                        anchors.margins: Theme.spacingS
                        text: keyBtn.active ? qsTr("Press keys…") : (AppSettings.shortcutsRevision, AppSettings.shortcut(modelData.id))
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeBase
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }

                    Keys.onPressed: event => {
                        if (!keyBtn.active)
                            return;
                        if (event.key === Qt.Key_Escape) {
                            preferencesDialog.capturingId = "";
                            AppSettings.capturing = false;
                            event.accepted = true;
                            return;
                        }
                        const seq = AppSettings.sequenceFromEvent(event.key, event.modifiers);
                        if (seq.length > 0) {
                            AppSettings.setShortcut(modelData.id, seq);
                            preferencesDialog.capturingId = "";
                            AppSettings.capturing = false;
                        }
                        event.accepted = true;
                    }

                    MouseArea {
                        id: capMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            preferencesDialog.capturingId = modelData.id;
                            AppSettings.capturing = true;
                            keyBtn.forceActiveFocus();
                        }
                    }
                }

                CButton {
                    iconName: "reset"
                    Layout.preferredWidth: 44
                    onClicked: {
                        AppSettings.resetShortcut(modelData.id);
                        preferencesDialog.capturingId = "";
                        AppSettings.capturing = false;
                    }
                }
            }
        }
    }
}
