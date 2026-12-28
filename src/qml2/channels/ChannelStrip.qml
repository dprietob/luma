pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Tira de canal (lienzo «Tira de canal»): estado, forma de onda, tiempo restante
// en grande, M/S/PFL, fader en dB con medidor, fundidos y transporte. La
// configuración (efectos, EQ, región) vive en el panel lateral.
Rectangle {
    id: strip

    required property var channel
    property bool editMode: false
    // Modo función: se toca el transporte y los faders, no la configuración.
    readonly property bool locked: ControlCommands.showMode
    readonly property bool selected: ControlCommands.selectedChannel === strip.channel.id
    readonly property bool flowActive: FlowManager.activeChannels.indexOf(strip.channel.id) >= 0
    readonly property var tl: strip.channel.timeline
    readonly property real duration: tl ? tl.durationSeconds : 0
    readonly property real endFraction: tl && tl.regionEnabled && tl.hasEnd ? tl.end : 1
    readonly property real startFraction: tl && tl.regionEnabled && tl.hasStart ? tl.start : 0
    readonly property bool running: strip.channel.isPlaying || strip.channel.isPaused
    readonly property real elapsed: running ? strip.channel.progress * duration : startFraction * duration
    readonly property real remaining: Math.max(0, endFraction * duration - elapsed)
    readonly property bool hasColor: strip.channel.color.a > 0
    // EQ activo con alguna banda fuera de 0 dB.
    readonly property bool eqModified: strip.channel.effects.eqEnabled && strip.channel.effects.eqBands.some(g => Math.abs(g) > 0.01)

    signal openPanel(string tab)

    implicitWidth: 200
    radius: Theme.radiusCard + 2
    color: Theme.panel
    border.width: selected ? 1.5 : 1
    border.color: selected ? Theme.accent : (flowActive ? Theme.fading : Theme.border)
    opacity: strip.channel.hasTrack && !strip.channel.audible ? 0.62 : 1

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Channel %1").arg(strip.channel.name)

    // Estado del canal: siempre texto y color.
    readonly property var status: {
        const ch = strip.channel;
        if (ch.loadState === 3)
            return {
                text: qsTr("Error"),
                tone: Theme.danger,
                textTone: Theme.dangerText
            };
        if (ch.loadState === 1)
            return {
                text: qsTr("Loading %1 %").arg(Math.round(ch.loadProgress * 100)),
                tone: Theme.accent,
                textTone: Theme.accentText
            };
        if (!ch.hasTrack)
            return {
                text: qsTr("Empty"),
                tone: Theme.textMuted,
                textTone: Theme.textSecondary
            };
        if (ch.fadeState === 1 || ch.fadeState === 2)
            return {
                text: ch.fadeState === 1 ? qsTr("Fade in") : qsTr("Fade out"),
                tone: Theme.fading,
                textTone: Theme.fadingText
            };
        if (ch.isPlaying)
            return {
                text: qsTr("Playing"),
                tone: Theme.playing,
                textTone: Theme.playingText
            };
        if (ch.isPaused)
            return {
                text: qsTr("Paused"),
                tone: Theme.paused,
                textTone: Theme.pausedText
            };
        return {
            text: qsTr("Ready"),
            tone: Theme.textSecondary,
            textTone: Theme.textSecondary
        };
    }

    TapHandler {
        acceptedButtons: Qt.LeftButton
        onTapped: ControlCommands.selectChannel(strip.channel.id)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: {
            ControlCommands.selectChannel(strip.channel.id);
            contextMenu.popup();
        }
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: Theme.s3
        spacing: 10

        // Franja con el color del canal, dentro de la caja con el mismo margen
        // que el resto de elementos.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 7
            radius: 3.5
            color: strip.hasColor ? strip.channel.color : Theme.borderActive
        }

        // 1 · Nombre, salida y estado
        Item {
            id: nameBox
            Layout.fillWidth: true
            implicitHeight: nameCol.implicitHeight
            property bool editing: false

            ColumnLayout {
                id: nameCol
                width: parent.width
                spacing: 6
                visible: !nameBox.editing
                Text {
                    Layout.fillWidth: true
                    text: strip.channel.name
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontMid
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    TapHandler {
                        onDoubleTapped: nameBox.editing = !strip.locked
                    }
                }
                Row {
                    spacing: 6
                    LStatusChip {
                        id: outputChip
                        readonly property var info: AudioDevices.outputs[strip.channel.output] || null
                        // Una salida sin destino suena por MAIN: se avisa en el color.
                        readonly property bool fallback: strip.channel.output > 0 && info !== null && !info.live
                        text: AudioDevices.outputNames[strip.channel.output] || "MAIN"
                        dot: false
                        tone: fallback ? Theme.paused : (strip.channel.output > 0 ? Theme.accent : Theme.textSecondary)
                        width: Math.min(implicitWidth, 90)
                        TapHandler {
                            enabled: !strip.locked
                            onTapped: outputMenu.popup()
                        }
                        HoverHandler {
                            id: outputHover
                            enabled: !strip.locked
                            cursorShape: Qt.PointingHandCursor
                        }
                        ToolTip.visible: outputHover.hovered
                        ToolTip.text: outputChip.fallback ? qsTr("Output %1 has no destination now: it plays through MAIN").arg(outputChip.text) : qsTr("Output: %1 (click to change)").arg(outputChip.text)
                        LMenu {
                            id: outputMenu
                            Repeater {
                                model: AudioDevices.outputs
                                delegate: LMenuItem {
                                    id: outItem
                                    required property var modelData
                                    text: outItem.modelData.live ? outItem.modelData.name : qsTr("%1 (→ MAIN)").arg(outItem.modelData.name)
                                    // Las salidas apagadas no se ofrecen (salvo la actual).
                                    visible: outItem.modelData.route >= 0 || outItem.modelData.bus === 0 || strip.channel.output === outItem.modelData.bus
                                    height: visible ? implicitHeight : 0
                                    checkable: true
                                    checked: strip.channel.output === outItem.modelData.bus
                                    onTriggered: ControlCommands.setOutput(strip.channel.id, outItem.modelData.bus)
                                }
                            }
                        }
                    }
                    LStatusChip {
                        text: strip.status.text
                        tone: strip.status.tone
                        textColor: strip.status.textTone
                    }
                }
                // Bucle, EQ modificado y efectos activos (clic: cambia el bucle
                // o abre la pestaña correspondiente del panel).
                Row {
                    spacing: 6
                    LIndicator {
                        text: qsTr("Loop")
                        iconPath: Icons.loop
                        active: strip.channel.loop
                        tone: Theme.fading
                        textTone: Theme.fadingText
                        tip: strip.channel.loop ? qsTr("Loop on · click to turn it off") : qsTr("Loop off · click to turn it on")
                        onClicked: ControlCommands.setLoop(strip.channel.id, !strip.channel.loop)
                    }
                    LIndicator {
                        text: qsTr("EQ")
                        active: strip.eqModified
                        tip: strip.eqModified ? qsTr("Equalizer modified · click to edit it") : qsTr("Equalizer flat · click to edit it")
                        onClicked: strip.openPanel("eq")
                    }
                    LIndicator {
                        text: qsTr("FX")
                        active: strip.channel.effects.anyEnabled
                        tip: strip.channel.effects.anyEnabled ? qsTr("Effects on · click to edit them") : qsTr("No effects · click to add one")
                        onClicked: strip.openPanel("effects")
                    }
                }
            }
            LTextField {
                id: nameField
                width: parent.width
                visible: nameBox.editing
                accessibleName: qsTr("Channel name")
                onAccepted: commit()
                onActiveFocusChanged: if (!activeFocus && nameBox.editing)
                    commit()
                Keys.onEscapePressed: nameBox.editing = false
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

        // Estados sin pista: vacía (soltar o elegir archivo), cargando, error.
        Rectangle {
            visible: strip.channel.loadState !== 2
            Layout.fillWidth: true
            Layout.preferredHeight: emptyCol.implicitHeight + 2 * Theme.s3
            radius: Theme.radiusCard
            color: strip.channel.loadState === 3 ? Theme.tint(Theme.danger, 0.08) : "transparent"
            border.color: strip.channel.loadState === 3 ? Theme.danger : Theme.borderActive
            border.width: strip.channel.loadState === 0 ? 1.5 : 1

            ColumnLayout {
                id: emptyCol
                anchors.fill: parent
                anchors.margins: Theme.s3
                spacing: Theme.s2
                Text {
                    Layout.fillWidth: true
                    text: {
                        switch (strip.channel.loadState) {
                        case 1:
                            return qsTr("Decoding · %1 %").arg(Math.round(strip.channel.loadProgress * 100));
                        case 3:
                            return qsTr("File not found");
                        default:
                            return qsTr("Drag a track here");
                        }
                    }
                    color: strip.channel.loadState === 3 ? Theme.dangerText : Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: strip.channel.loadState === 3 ? Font.DemiBold : Font.Normal
                    wrapMode: Text.WordWrap
                }
                Rectangle {
                    visible: strip.channel.loadState === 1
                    Layout.fillWidth: true
                    implicitHeight: 4
                    radius: 2
                    color: Theme.border
                    Rectangle {
                        width: parent.width * strip.channel.loadProgress
                        height: parent.height
                        radius: 2
                        color: Theme.accent
                    }
                }
                Text {
                    visible: strip.channel.loadState === 3
                    Layout.fillWidth: true
                    text: Fmt.fileName(strip.channel.filePath)
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideMiddle
                }
                LButton {
                    visible: strip.channel.loadState !== 1
                    enabled: !strip.locked
                    compact: true
                    variant: "secondary"
                    text: strip.channel.loadState === 3 ? qsTr("Relocate file…") : qsTr("Choose file")
                    onClicked: trackDialog.open()
                }
            }
        }

        // 2 · Forma de onda con cabezal
        WaveformItem {
            id: wave
            visible: strip.channel.loadState === 2
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            peaks: strip.tl ? strip.tl.waveform : []
            progress: strip.running ? strip.channel.progress : strip.startFraction
            regionStart: strip.tl && strip.tl.regionEnabled && strip.tl.hasStart ? strip.tl.start : -1
            regionEnd: strip.tl && strip.tl.regionEnabled && strip.tl.hasEnd ? strip.tl.end : -1
            regionEditable: !strip.locked
            bars: 40
            playedColor: strip.hasColor ? strip.channel.color : Theme.fading
            pendingColor: Theme.borderActive
            cursorColor: Theme.text
            backgroundColor: Theme.bg
            regionColor: Theme.tint(Theme.accent, 0.16)
            onSeekRequested: fraction => ControlCommands.setPlayhead(strip.channel.id, fraction * strip.duration)
            onRegionRequested: (a, b) => {
                ControlCommands.setRegionStart(strip.channel.id, a);
                ControlCommands.setRegionEnd(strip.channel.id, b);
                ControlCommands.setRegionEnabled(strip.channel.id, true);
            }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Waveform: click to jump, drag to mark the region")
        }

        // 3 · Tiempo restante en grande
        ColumnLayout {
            visible: strip.channel.loadState === 2
            Layout.fillWidth: true
            spacing: 0
            Text {
                text: "−" + Fmt.time(strip.remaining, false)
                color: strip.channel.isPlaying && strip.remaining <= 10 ? Theme.dangerText : Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: 30
                font.weight: Font.Bold
                font.letterSpacing: -0.5
                Accessible.name: qsTr("Remaining %1").arg(Fmt.time(strip.remaining, false))
            }
            Text {
                text: qsTr("%1 of %2").arg(Fmt.time(strip.elapsed, false)).arg(Fmt.time((strip.endFraction - strip.startFraction) * strip.duration, false))
                color: Theme.textSecondary
                font.family: Theme.monoFamily
                font.pixelSize: 12
            }
        }

        // 4 · Mute, solo y PFL
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            LButton {
                Layout.fillWidth: true
                text: "M"
                checkable: true
                checked: strip.channel.muted
                activeColor: Theme.danger
                activeTextColor: Theme.dangerText
                accessibleName: qsTr("Mute")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("Mute: silences this channel")
                bold: true
                onToggled: ControlCommands.mute(strip.channel.id, checked)
            }
            LButton {
                Layout.fillWidth: true
                text: "S"
                checkable: true
                checked: strip.channel.solo
                activeColor: Theme.paused
                activeTextColor: Theme.pausedText
                accessibleName: qsTr("Solo")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("Solo: only soloed channels play on the main output")
                bold: true
                onToggled: ControlCommands.solo(strip.channel.id, checked)
            }
            LButton {
                Layout.fillWidth: true
                text: "PFL"
                fontSize: Theme.fontSmall
                checkable: true
                checked: strip.channel.pfl
                activeColor: Theme.fading
                activeTextColor: Theme.fadingText
                accessibleName: qsTr("Pre-fader listen")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("PFL: listen to this channel on the auxiliary output (headphones), before the fader")
                bold: true
                onToggled: ControlCommands.pfl(strip.channel.id, checked)
            }
        }

        // 5 · Fader en dB con medidor de pico
        // Ancho natural (todo de ancho fijo) y centrado en la tira.
        RowLayout {
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            Layout.alignment: Qt.AlignHCenter
            spacing: Theme.s2

            DbScaleLabels {
                Layout.fillHeight: true
                Layout.preferredWidth: 24
                inset: 17
            }
            FaderItem {
                id: fader
                Layout.fillHeight: true
                Layout.preferredWidth: 28
                value: strip.channel.volume
                fading: strip.channel.fadeState !== 0
                fadeTarget: strip.channel.fadeTarget
                trackColor: Theme.border
                fillColor: Theme.borderActive
                thumbColor: Theme.text
                thumbBorderColor: Theme.bg
                fadeColor: Theme.fading
                focusColor: Theme.focus
                showFill: false
                activeFocusOnTab: true
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Volume of %1").arg(strip.channel.name)
                onMoved: gain => ControlCommands.setVolume(strip.channel.id, gain)
                onResetRequested: ControlCommands.setVolume(strip.channel.id, 1.0)
            }
            MeterItem {
                Layout.fillHeight: true
                Layout.preferredWidth: 23
                Layout.topMargin: 17
                Layout.bottomMargin: 17
                levelLeft: strip.channel.vuLeft
                levelRight: strip.channel.vuRight
                clipped: strip.channel.clipped
                trackColor: Theme.bg
                okColor: Theme.playing
                warnColor: Theme.paused
                clipColor: Theme.danger
                holdColor: Theme.text
                TapHandler {
                    onTapped: ControlCommands.resetClip(strip.channel.id)
                }
            }
            // Lectura en dB con ancho fijo (el del texto más ancho posible): si
            // cambiara con el valor, la fila centrada movería el fader.
            ColumnLayout {
                Layout.fillHeight: true
                Layout.preferredWidth: Math.ceil(Math.max(widestValue.advanceWidth, widestTarget.advanceWidth))
                spacing: 2
                TextMetrics {
                    id: widestValue
                    font.family: Theme.monoFamily
                    font.pixelSize: 14
                    font.weight: Font.Bold
                    text: "−88.8"
                }
                TextMetrics {
                    id: widestTarget
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                    text: "→ −88.8"
                }
                Item {
                    Layout.fillHeight: true
                }
                Text {
                    Layout.alignment: Qt.AlignRight
                    text: Fmt.gainDb(strip.channel.volume)
                    color: Theme.text
                    font.family: Theme.monoFamily
                    font.pixelSize: 14
                    font.weight: Font.Bold
                }
                Text {
                    Layout.alignment: Qt.AlignRight
                    text: "dB"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.alignment: Qt.AlignRight
                    Layout.topMargin: 6
                    visible: strip.channel.fadeState !== 0
                    text: "→ " + Fmt.db(strip.channel.fadeTargetDb)
                    color: Theme.fadingText
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.alignment: Qt.AlignRight
                    Layout.topMargin: 6
                    visible: strip.channel.clipped
                    text: qsTr("CLIP")
                    color: Theme.dangerText
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.Bold
                }
            }
        }

        // 6 · Fundidos con etiqueta
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                LButton {
                    Layout.fillWidth: true
                    iconPath: Icons.fadeIn
                    iconSize: 18
                    accessibleName: qsTr("Fade in")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Fade in")
                    checkable: true
                    checked: strip.channel.fadeState === 1
                    activeColor: Theme.fading
                    activeTextColor: Theme.fadingText
                    enabled: strip.channel.hasTrack
                    onClicked: {
                        checked = Qt.binding(() => strip.channel.fadeState === 1);
                        if (strip.channel.fadeState === 1)
                            ControlCommands.cancelFade(strip.channel.id);
                        else
                            ControlCommands.fadeIn(strip.channel.id);
                    }
                }
                LButton {
                    Layout.fillWidth: true
                    iconPath: Icons.fadeOut
                    iconSize: 18
                    accessibleName: qsTr("Fade out")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Fade out")
                    checkable: true
                    checked: strip.channel.fadeState === 2
                    activeColor: Theme.fading
                    activeTextColor: Theme.fadingText
                    enabled: strip.channel.hasTrack
                    onClicked: {
                        checked = Qt.binding(() => strip.channel.fadeState === 2);
                        if (strip.channel.fadeState === 2)
                            ControlCommands.cancelFade(strip.channel.id);
                        else
                            ControlCommands.fadeOut(strip.channel.id);
                    }
                }
            }
            LButton {
                Layout.alignment: Qt.AlignHCenter
                variant: "tertiary"
                compact: true
                text: qsTr("%1 s · %2").arg(strip.channel.fadeSeconds).arg(FadeModes.labelAt(strip.channel.fadeMode).toLowerCase())
                accessibleName: qsTr("Fade duration and curve")
                onClicked: strip.openPanel("channel")
            }
        }

        // 7 · Transporte
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            LButton {
                Layout.fillWidth: true
                Layout.preferredWidth: 3
                implicitHeight: 46
                variant: strip.channel.isPlaying ? "primary" : "secondary"
                iconPath: strip.channel.isPlaying ? Icons.pause : Icons.play
                iconSize: 18
                accessibleName: strip.channel.isPlaying ? qsTr("Pause") : qsTr("Play")
                enabled: strip.channel.hasTrack
                fgOverride: strip.channel.isPlaying ? Theme.textOnPlaying : "transparent"
                background: Rectangle {
                    radius: Theme.radiusButton
                    color: strip.channel.isPlaying ? Theme.playing : (parent.hovered ? Theme.raisedHover : Theme.raised)
                    border.width: strip.channel.isPlaying ? 0 : 1
                    border.color: Theme.border
                    opacity: parent.enabled ? 1 : 0.55
                    LFocusRing {
                        target: parent.parent
                    }
                }
                onClicked: ControlCommands.togglePlay(strip.channel.id)
            }
            LButton {
                Layout.fillWidth: true
                Layout.preferredWidth: 2
                implicitHeight: 46
                iconPath: Icons.stop
                iconSize: 14
                accessibleName: qsTr("Stop")
                enabled: strip.running
                onClicked: ControlCommands.stop(strip.channel.id)
            }
        }
    }

    // Soltar una pista de la biblioteca o un archivo del sistema.
    DropArea {
        id: trackDrop
        anchors.fill: parent
        enabled: !strip.locked
        keys: ["trackFile", "text/uri-list"]
        onDropped: drop => {
            if (drop.source && drop.source.filePath !== undefined) {
                ControlCommands.bindTrack(strip.channel.id, drop.source.filePath);
                drop.accept();
            } else if (drop.hasUrls && drop.urls.length > 0) {
                ControlCommands.bindTrackUrl(strip.channel.id, drop.urls[0]);
                drop.accept();
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: Theme.tint(Theme.accent, 0.08)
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

    FileDialog {
        id: trackDialog
        title: qsTr("Bind file to channel %1").arg(strip.channel.name)
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: ControlCommands.bindTrackUrl(strip.channel.id, selectedFile)
    }

    LMenu {
        id: contextMenu
        LMenuItem {
            text: qsTr("Bind track…")
            enabled: !strip.locked
            onTriggered: trackDialog.open()
        }
        LMenuItem {
            text: qsTr("Unbind channel")
            enabled: strip.channel.hasTrack && !strip.locked
            onTriggered: ControlCommands.unbindChannel(strip.channel.id)
        }
        MenuSeparator {}
        LMenuItem {
            text: qsTr("Rename")
            enabled: !strip.locked
            onTriggered: nameBox.editing = true
        }
        LMenuItem {
            text: qsTr("Set color…")
            enabled: !strip.locked
            onTriggered: colorDialog.open()
        }
        LMenuItem {
            text: qsTr("Reset color")
            enabled: !strip.locked
            onTriggered: ControlCommands.resetChannelColor(strip.channel.id)
        }
        MenuSeparator {}
        LMenuItem {
            text: qsTr("Effects…")
            onTriggered: strip.openPanel("effects")
        }
        LMenuItem {
            text: qsTr("Region…")
            onTriggered: strip.openPanel("region")
        }
        LMenuItem {
            text: strip.channel.loop ? qsTr("Stop looping") : qsTr("Loop")
            onTriggered: ControlCommands.setLoop(strip.channel.id, !strip.channel.loop)
        }
    }
}
