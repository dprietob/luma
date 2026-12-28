pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Preferencias en pestañas: Audio, Interfaz, Atajos, Proyecto, Control externo y
// Mesa de control.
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
        ControlSurface.cancelLearn();
        ControlSurface.cancelCalibration();
    }

    LTabBar {
        Layout.fillWidth: true
        model: [qsTr("Audio"), qsTr("Interface"), qsTr("Shortcuts"), qsTr("Project"), qsTr("External control"), qsTr("Control surface")]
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
                    label: qsTr("Audio system")
                    hint: qsTr("JACK also covers PipeWire (through pipewire-jack): Luma appears as «Luma» in qpwgraph or Carla. Automatic uses JACK/PipeWire when its server is running and ALSA otherwise.")
                    LComboBox {
                        id: systemCombo
                        implicitWidth: 240
                        readonly property var apis: AudioDevices.hostApis
                        model: [qsTr("Automatic")].concat(apis.map(a => a.indexOf("JACK") >= 0 ? qsTr("JACK / PipeWire") : a))
                        currentIndex: AudioDevices.hostApi.length > 0 ? Math.max(0, apis.indexOf(AudioDevices.hostApi) + 1) : 0
                        onActivated: i => AudioDevices.hostApi = i === 0 ? "" : apis[i - 1]
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Main device")
                    hint: AudioEngine.audioRunning ? qsTr("%1 kHz · %2 ms latency · %n glitch(es)", "", AudioEngine.glitches).arg(Fmt.number(AudioEngine.sampleRate / 1000, 1)).arg(Fmt.number(AudioEngine.latencyMs, 1)) : qsTr("The audio output is not running.")
                    DeviceCombo {
                        current: AudioDevices.mainOutput
                        onChosen: name => AudioDevices.mainOutput = name
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Second device (optional)")
                    hint: qsTr("Another card or headphones. By default the AUX output and PFL go here.")
                    DeviceCombo {
                        noneText: qsTr("None")
                        current: AudioDevices.auxOutput
                        onChosen: name => AudioDevices.auxOutput = name
                    }
                }
                FieldRow {
                    Layout.fillWidth: true
                    label: qsTr("Block size")
                    hint: qsTr("Smaller blocks mean less latency but more risk of glitches. With JACK/PipeWire the server decides. Changing it restarts the audio output.")
                    LComboBox {
                        implicitWidth: 140
                        readonly property var sizes: [0, 64, 128, 256, 512, 1024, 2048]
                        model: sizes.map(v => v === 0 ? qsTr("Automatic") : qsTr("%1 samples").arg(v))
                        currentIndex: Math.max(0, sizes.indexOf(AudioDevices.bufferFrames))
                        onActivated: i => AudioDevices.bufferFrames = sizes[i]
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

                // --- Salidas (buses) ---
                LSectionTitle {
                    Layout.topMargin: Theme.s2
                    text: qsTr("Outputs")
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Each channel goes to one output. Each output is a pair of channels of the main or the second device; an output that is off, or that the device doesn't have, plays through MAIN. Saved with the project.")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: AudioDevices.outputs
                    delegate: RowLayout {
                        id: outRow
                        required property var modelData
                        readonly property int bus: modelData.bus
                        readonly property bool missing: !modelData.live && modelData.route >= 0
                        Layout.fillWidth: true
                        spacing: Theme.s3
                        // Medidor estéreo del bus.
                        Row {
                            spacing: 2
                            Repeater {
                                model: 2
                                delegate: Rectangle {
                                    id: meter
                                    required property int index
                                    readonly property real level: {
                                        const v = AudioDevices.outputLevels[outRow.bus * 2 + meter.index] || 0;
                                        return v > 0 ? Math.max(0, Math.min(1, (20 * Math.log10(v) + 60) / 60)) : 0;
                                    }
                                    width: 4
                                    height: 24
                                    radius: 2
                                    color: Theme.raised
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: parent.height * meter.level
                                        radius: 2
                                        color: meter.level > 0.95 ? Theme.danger : Theme.playing
                                    }
                                }
                            }
                        }
                        LTextField {
                            implicitWidth: 130
                            text: outRow.modelData.name
                            accessibleName: qsTr("Output %1 name").arg(outRow.bus + 1)
                            enabled: !ControlCommands.showMode
                            maximumLength: 24
                            onEditingFinished: AudioDevices.setOutputName(outRow.bus, text)
                        }
                        LComboBox {
                            id: destCombo
                            Layout.fillWidth: true
                            accessibleName: qsTr("%1 destination").arg(outRow.modelData.name)
                            enabled: !ControlCommands.showMode
                            // MAIN no se puede apagar ni llevar al segundo dispositivo.
                            readonly property var options: AudioDevices.destinations.filter(d => outRow.bus !== 0 || d.route === 0)
                            readonly property int selected: options.findIndex(d => d.route === outRow.modelData.route && d.pair === outRow.modelData.pair)
                            model: destCombo.selected >= 0 ? options.map(d => d.label) : options.map(d => d.label).concat([outRow.modelData.destination])
                            currentIndex: destCombo.selected >= 0 ? destCombo.selected : options.length
                            onActivated: i => {
                                if (i < destCombo.options.length)
                                    AudioDevices.setOutputDestination(outRow.bus, destCombo.options[i].route, destCombo.options[i].pair);
                            }
                        }
                        LIcon {
                            visible: outRow.missing
                            path: Icons.warning
                            size: 16
                            color: Theme.pausedText
                            HoverHandler {
                                id: warnHover
                            }
                            ToolTip.visible: warnHover.hovered
                            ToolTip.text: qsTr("The device doesn't have these channels now: this output plays through MAIN.")
                        }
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
                    label: qsTr("Pan law")
                    hint: qsTr("Constant power keeps the level when panning. Balance is how Luma 1.0 panned: projects from 1.0 open with it so they sound the same.")
                    LSegmented {
                        compact: true
                        model: [qsTr("Constant power"), qsTr("Balance")]
                        currentIndex: AudioEngine.panLaw
                        onActivated: i => ControlCommands.setPanLaw(i)
                    }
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

            // --- Mesa de control ---
            SurfaceTab {}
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
        property string noneText: qsTr("System default")
        signal chosen(string name)
        implicitWidth: 240
        readonly property var names: [noneText].concat(AudioDevices.outputDevices.map(d => d.channels > 2 ? qsTr("%1 (%2 ch)").arg(d.name).arg(d.channels) : d.name))
        readonly property var plainNames: [""].concat(AudioDevices.outputDevices.map(d => d.name))
        model: names
        currentIndex: current.length > 0 ? Math.max(0, plainNames.indexOf(current)) : 0
        onActivated: i => combo.chosen(plainNames[i])
    }
}
