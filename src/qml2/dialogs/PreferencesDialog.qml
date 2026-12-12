pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Preferencias en pestañas: Audio, Interfaz, Atajos, Proyecto y Control externo.
LDialog {
    id: prefs
    property int tab: 0
    property string capturingId: ""

    function openTab(i) {
        prefs.tab = i;
        // Sin reiniciar el audio: abrir Preferencias no debe cortar lo que suena.
        AudioDevices.reloadList();
        prefs.open();
    }

    title: qsTr("Preferences")
    width: Math.min(720, (parent ? parent.width : 900) - 48)
    height: Math.min(640, (parent ? parent.height : 700) - 48)
    acceptText: qsTr("Close")
    showReject: false
    // Cada pestaña empieza arriba: si no, al venir de una larga (Control externo)
    // la corta quedaría fuera de la vista.
    onTabChanged: scroll.contentItem.contentY = 0
    onAboutToShow: scroll.contentItem.contentY = 0
    onClosed: {
        prefs.capturingId = "";
        AppSettings.capturing = false;
        ExternalControl.cancelLearn();
    }

    LTabBar {
        Layout.fillWidth: true
        model: [qsTr("Audio"), qsTr("Interface"), qsTr("Shortcuts"), qsTr("Project"), qsTr("External control")]
        currentIndex: prefs.tab
        onActivated: i => prefs.tab = i
    }

    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        // Alto de la pestaña visible, no el de la más alta (sin hueco vacío al final).
        contentHeight: stack.height
        clip: true

        StackLayout {
            id: stack
            readonly property Item current: currentIndex >= 0 && currentIndex < children.length ? children[currentIndex] : null
            width: scroll.availableWidth
            height: current ? current.implicitHeight : 0
            currentIndex: prefs.tab

            // --- Audio ---
            ColumnLayout {
                spacing: Theme.s4
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Main output")
                    hint: AudioEngine.audioRunning ? qsTr("%1 kHz · %2 ms latency · %n glitch(es)", "", AudioEngine.glitches).arg(Fmt.number(AudioEngine.sampleRate / 1000, 1)).arg(Fmt.number(AudioEngine.latencyMs, 1)) : qsTr("The audio output is not running.")
                    DeviceCombo {
                        current: AudioDevices.mainOutput
                        onChosen: name => AudioDevices.mainOutput = name
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Auxiliary output (AUX and PFL)")
                    hint: qsTr("Headphones for previewing tracks and channels in PFL.")
                    DeviceCombo {
                        current: AudioDevices.auxOutput
                        onChosen: name => AudioDevices.auxOutput = name
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Search for new devices")
                    hint: qsTr("For devices connected after Luma started. It restarts the audio output: playback cuts out for a moment.")
                    LButton {
                        compact: true
                        iconPath: Icons.relocate
                        text: qsTr("Search")
                        onClicked: AudioDevices.refresh()
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Pan law")
                    hint: qsTr("Constant power keeps the level when panning. Balance is how Luma 1.0 panned.")
                    LSegmented {
                        compact: true
                        model: [qsTr("Constant power"), qsTr("Balance")]
                        currentIndex: AppSettings.panLaw
                        onActivated: i => AppSettings.panLaw = i
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Audio cache size")
                    hint: qsTr("Decoded tracks kept in memory.")
                    LNumberField {
                        value: AppSettings.audioCacheMB
                        decimals: 0
                        minimum: 0
                        maximum: 65536
                        unit: "MB"
                        implicitWidth: 110
                        onCommitted: v => AppSettings.audioCacheMB = Math.round(v)
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Rewarm current project cache")
                    hint: qsTr("Decodes all project tracks into memory now.")
                    LButton {
                        compact: true
                        text: AudioEngine.warming ? qsTr("Warming…") : qsTr("Rewarm")
                        enabled: !AudioEngine.warming && ProjectManager.hasProject
                        onClicked: AudioEngine.warmTrackCache()
                    }
                }
            }

            // --- Interfaz ---
            ColumnLayout {
                spacing: Theme.s4
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Theme")
                    LSegmented {
                        compact: true
                        model: [qsTr("Dark"), qsTr("Light")]
                        currentIndex: AppSettings.lightTheme ? 1 : 0
                        onActivated: i => AppSettings.lightTheme = i === 1
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Window without system frame")
                    hint: qsTr("Applied after restart.")
                    LSwitch {
                        checked: AppSettings.frameless
                        onToggled: AppSettings.frameless = checked
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Language")
                    hint: qsTr("Applied after restart.")
                    LComboBox {
                        implicitWidth: 200
                        readonly property var langs: AppSettings.availableLanguages()
                        model: langs.map(l => l.name)
                        currentIndex: Math.max(0, langs.findIndex(l => l.code === AppSettings.language))
                        onActivated: i => AppSettings.language = langs[i].code
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Open the last project on startup")
                    LSwitch {
                        checked: AppSettings.openLastOnStartup
                        onToggled: AppSettings.openLastOnStartup = checked
                    }
                }
                LSectionTitle {
                    Layout.topMargin: Theme.s3
                    text: qsTr("Show")
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Minimum time between two GOs")
                    hint: qsTr("A second GO that arrives sooner is ignored: double presses, bouncing pedals or two controls at once. 0 turns the protection off.")
                    LNumberField {
                        value: AppSettings.goGuardMs
                        decimals: 0
                        minimum: 0
                        maximum: 2000
                        unit: "ms"
                        implicitWidth: 110
                        accessibleName: qsTr("Minimum time between two GOs in milliseconds")
                        onCommitted: v => AppSettings.goGuardMs = Math.round(v)
                    }
                }
            }

            // --- Atajos ---
            ColumnLayout {
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    Layout.bottomMargin: Theme.s2
                    text: qsTr("Click a shortcut and press the new keys. Esc cancels.")
                    color: Theme.textSecondary
                    font.pixelSize: 12
                }
                Repeater {
                    model: (AppSettings.shortcutsRevision, AppSettings.shortcutList())
                    delegate: RowLayout {
                        id: scRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Theme.s2
                        Text {
                            Layout.fillWidth: true
                            text: scRow.modelData.label
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        LButton {
                            id: keyBtn
                            readonly property bool active: prefs.capturingId === scRow.modelData.id
                            compact: true
                            mono: true
                            implicitWidth: 150
                            text: active ? qsTr("Press keys…") : (scRow.modelData.sequence.length > 0 ? scRow.modelData.sequence : "—")
                            checkable: true
                            checked: active
                            accessibleName: qsTr("Shortcut for %1").arg(scRow.modelData.label)
                            onClicked: {
                                checked = Qt.binding(() => keyBtn.active);
                                prefs.capturingId = scRow.modelData.id;
                                AppSettings.capturing = true;
                                keyBtn.forceActiveFocus();
                            }
                            Keys.onPressed: event => {
                                if (!keyBtn.active)
                                    return;
                                event.accepted = true;
                                if (event.key === Qt.Key_Escape) {
                                    prefs.capturingId = "";
                                    AppSettings.capturing = false;
                                    return;
                                }
                                const seq = AppSettings.sequenceFromEvent(event.key, event.modifiers);
                                if (seq.length === 0)
                                    return;
                                AppSettings.setShortcut(scRow.modelData.id, seq);
                                prefs.capturingId = "";
                                AppSettings.capturing = false;
                            }
                        }
                        LButton {
                            compact: true
                            variant: "tertiary"
                            iconPath: Icons.undo
                            iconSize: 13
                            enabled: !scRow.modelData.isDefault
                            accessibleName: qsTr("Restore default shortcut")
                            onClicked: AppSettings.resetShortcut(scRow.modelData.id)
                        }
                    }
                }
            }

            // --- Proyecto ---
            ColumnLayout {
                spacing: Theme.s4
                Text {
                    visible: !ProjectManager.hasProject || ControlCommands.showMode
                    Layout.fillWidth: true
                    text: ControlCommands.showMode ? qsTr("Show mode is on: project settings are locked.") : qsTr("Open a project to change these settings.")
                    color: Theme.textSecondary
                }
                FieldRow {
                    Layout.fillWidth: true
                    enabled: ProjectManager.hasProject && !ControlCommands.showMode
                    label: qsTr("Number of channels")
                    hint: qsTr("Between 1 and 40 · applies to every preset. Removing channels unbinds their tracks.")
                    LNumberField {
                        id: countField
                        value: AudioEngine.channelCount
                        decimals: 0
                        minimum: 1
                        maximum: 40
                        onCommitted: v => {
                            const n = Math.round(v);
                            if (n < AudioEngine.channelCount) {
                                reduceDialog.pending = n;
                                reduceDialog.open();
                            } else if (n !== AudioEngine.channelCount) {
                                ControlCommands.setChannelCount(n);
                            }
                        }
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    enabled: ProjectManager.hasProject && !ControlCommands.showMode
                    label: qsTr("Preset crossfade")
                    hint: qsTr("Channels that change track fade out over this time; the ones that keep their track glide to the new volume. Saved with the project.")
                    LNumberField {
                        value: PresetManager.crossfadeSeconds
                        minimum: 0
                        maximum: 30
                        unit: "s"
                        onCommitted: v => ControlCommands.setPresetCrossfade(v)
                    }
                }
            }

            // --- Control externo ---
            ExternalControlTab {}
        }
    }

    LDialog {
        id: reduceDialog
        property int pending: 0
        title: qsTr("Remove channels?")
        message: qsTr("Channels above %1 will be removed from every preset, with their tracks and settings.").arg(pending)
        acceptText: qsTr("Remove")
        dangerous: true
        onAccepted: ControlCommands.setChannelCount(pending)
    }

    component DeviceCombo: LComboBox {
        id: combo
        property string current: ""
        signal chosen(string name)
        implicitWidth: 240
        readonly property var names: [qsTr("System default")].concat(AudioDevices.outputDevices.map(d => d.name))
        model: names
        currentIndex: current.length > 0 ? Math.max(0, names.indexOf(current)) : 0
        onActivated: i => combo.chosen(i === 0 ? "" : names[i])
    }
}
