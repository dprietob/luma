pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Window

// Ventana de Luma 2.0: bienvenida o espacio de trabajo, diálogos globales y
// atajos de teclado (una función entera se puede llevar sin ratón).
ApplicationWindow {
    id: root

    width: 1440
    height: 900
    minimumWidth: 1280
    minimumHeight: 720
    visible: true
    title: ProjectManager.hasProject ? ProjectManager.projectName + " — Luma" : "Luma"
    color: Theme.bg
    flags: AppSettings.frameless ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontBase
    // Colores de los tooltips (estilo Basic) acordes con el tema.
    palette.toolTipBase: Theme.raised
    palette.toolTipText: Theme.text

    // Mientras se escribe en un campo, las teclas sueltas no son atajos.
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.cursorPosition !== undefined
    readonly property bool shortcutsOn: !AppSettings.capturing && ProjectManager.hasProject && !ProjectManager.loading
    readonly property bool keysOn: shortcutsOn && !typing

    // --- Modo función ---
    // Acción pendiente de confirmar al salir del modo función (cerrar, abrir…).
    property var afterShowExit: null
    property bool closeConfirmed: false
    // El editor de flujos está abierto (no se entra en modo función desde él).
    property bool flowEditorOpen: false

    function toggleShowMode() {
        if (!ControlCommands.showMode) {
            ControlCommands.showMode = true;
            toast.show(qsTr("Show mode: editing is locked"), false);
            return;
        }
        root.confirmLeaveShow(qsTr("Leave show mode?"), qsTr("Editing will be unlocked: regions, effects, cues, flows and assignments can be changed again."), qsTr("Unlock"), null);
    }
    // Ejecuta fn; en modo función, antes pide confirmación y sale del modo.
    function guardShow(title, message, acceptText, fn) {
        if (!ControlCommands.showMode) {
            fn();
            return;
        }
        root.confirmLeaveShow(title, message, acceptText, fn);
    }
    function confirmLeaveShow(title, message, acceptText, fn) {
        root.afterShowExit = fn;
        showExitDialog.title = title;
        showExitDialog.message = message;
        showExitDialog.acceptText = acceptText;
        showExitDialog.open();
    }

    function saveProject() {
        if (ProjectManager.save())
            toast.show(qsTr("Project saved"), false);
        else if (ProjectManager.recoveryAvailable)
            toast.show(qsTr("Decide first whether to recover the autosave."), true);
        else
            toast.show(qsTr("The project could not be saved."), true);
    }

    Component.onCompleted: {
        root.width = Math.min(Screen.desktopAvailableWidth, Math.max(root.minimumWidth, AppSettings.windowWidth));
        root.height = Math.min(Screen.desktopAvailableHeight, Math.max(root.minimumHeight, AppSettings.windowHeight));
        if (AppSettings.windowMaximized)
            root.showMaximized();
    }
    onClosing: close => {
        // Cerrar Luma en plena función: solo tras confirmarlo.
        if (ControlCommands.showMode && !root.closeConfirmed) {
            close.accepted = false;
            root.confirmLeaveShow(qsTr("Close Luma during the show?"), qsTr("Show mode is on. Closing Luma stops all the audio."), qsTr("Close Luma"), () => {
                root.closeConfirmed = true;
                root.close();
            });
            return;
        }
        AppSettings.windowMaximized = root.visibility === Window.Maximized;
        if (root.visibility !== Window.Maximized) {
            AppSettings.windowWidth = root.width;
            AppSettings.windowHeight = root.height;
        }
    }

    Loader {
        id: screen
        anchors.fill: parent
        sourceComponent: ProjectManager.loading ? splash : (ProjectManager.hasProject ? workspace : welcome)
    }
    Component {
        id: splash
        SplashScreen {}
    }
    Component {
        id: welcome
        WelcomeScreen {
            onNewProjectRequested: n => newProject.openWith(n)
            onOpenRequested: openDialog.open()
            onImportRequested: packageDialog.startImport()
            onPreferencesRequested: preferences.openTab(1)
        }
    }
    Component {
        id: workspace
        Workspace {
            onPreferencesRequested: tab => preferences.openTab(tab)
            onSaveRequested: root.saveProject()
            onPackageRequested: packageDialog.startExport()
            onShowModeToggleRequested: root.toggleShowMode()
            onEditingFlowChanged: root.flowEditorOpen = editingFlow !== ""
            Component.onDestruction: root.flowEditorOpen = false
            onToastRequested: (text, error) => toast.show(text, error)
            onCloseProjectRequested: root.guardShow(qsTr("Close the project during the show?"), qsTr("Show mode is on. Closing the project stops all the audio."), qsTr("Close project"), () => ProjectManager.closeProject())
        }
    }

    // --- Avisos ---
    LToast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 96
    }
    Connections {
        target: AudioEngine
        function onErrorOccurred(message) {
            toast.show(message, true);
        }
    }
    // Avisos al abrir un proyecto (p. ej. efectos de la 1.0 que ya no existen).
    LDialog {
        id: noticeDialog
        title: qsTr("About this project")
        acceptText: qsTr("OK")
        showReject: false
    }
    Connections {
        target: SessionManager
        function onNoticeOccurred(message) {
            noticeDialog.message = message;
            noticeDialog.open();
        }
    }
    Connections {
        target: ControlCommands
        // Una edición que llega en modo función (teclado, OSC, mesa…).
        function onRejectedInShowMode(name) {
            toast.show(qsTr("Show mode: editing is locked (%1 to unlock)").arg(AppSettings.shortcut("showMode")), true);
        }
    }
    Connections {
        target: CueList
        function onRehearsalStarted(index, sounding, skippedFlows) {
            let text = qsTr("Rehearsal from cue %1 · %n channel(s) sounding", "", sounding).arg(index + 1);
            if (skippedFlows > 0)
                text += " · " + qsTr("earlier flows are not restored");
            toast.show(text, false);
        }
    }
    LDialog {
        id: showExitDialog
        rejectText: qsTr("Stay in show mode")
        onAccepted: {
            ControlCommands.showMode = false;
            const fn = root.afterShowExit;
            root.afterShowExit = null;
            if (fn)
                fn();
        }
        onRejected: root.afterShowExit = null
    }
    Rectangle {
        id: loadingToast
        z: 99
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 96
        width: loadingRow.implicitWidth + 2 * Theme.s4
        height: 40
        radius: Theme.radiusCard
        color: Theme.panel
        border.color: Theme.borderActive
        opacity: PresetManager.loading && !toast.visible ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation {
                duration: 150
            }
        }
        Row {
            id: loadingRow
            anchors.centerIn: parent
            spacing: Theme.s2
            BusyIndicator {
                width: 20
                height: 20
                running: loadingToast.visible
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Loading tracks… %1 %").arg(Math.round(PresetManager.loadProgress * 100))
                color: Theme.text
            }
        }
    }

    // --- Diálogos globales ---
    NewProjectDialog {
        id: newProject
    }
    PreferencesDialog {
        id: preferences
    }
    MissingTracksDialog {}
    PackageDialog {
        id: packageDialog
        onFinished: (text, error) => toast.show(text, error)
    }
    FileDialog {
        id: openDialog
        title: qsTr("Open project")
        nameFilters: [qsTr("Luma projects (*.luma *.lumapkg)"), qsTr("Luma project (*.luma)"), qsTr("Luma project package (*.lumapkg)")]
        // Un paquete se desempaqueta primero (se pregunta dónde).
        onAccepted: String(selectedFile).toLowerCase().endsWith(".lumapkg") ? packageDialog.importFile(selectedFile) : ProjectManager.openProjectFromUrl(selectedFile)
    }
    LDialog {
        id: recoveryDialog
        title: qsTr("Recover unsaved changes?")
        message: qsTr("Luma closed without saving this project. An autosave with more recent changes was found. Recover it?")
        acceptText: qsTr("Recover")
        rejectText: qsTr("Discard")
        closePolicy: Popup.NoAutoClose
        onAccepted: ProjectManager.recoverAutosave()
        onRejected: ProjectManager.discardAutosave()
    }
    Connections {
        target: ProjectManager
        function onRecoveryAvailableChanged() {
            if (ProjectManager.recoveryAvailable)
                recoveryDialog.open();
        }
    }

    // --- Atajos ---
    component Act: Shortcut {
        property string action: ""
        property bool single: false // tecla sin modificadores: no mientras se escribe
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut(action))
        enabled: single ? root.keysOn : root.shortcutsOn
    }

    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("newProject"))
        enabled: !AppSettings.capturing
        onActivated: root.guardShow(qsTr("Create a project during the show?"), qsTr("Show mode is on. Opening another project stops all the audio."), qsTr("Continue"), () => newProject.openWith(12))
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("openProject"))
        enabled: !AppSettings.capturing
        onActivated: root.guardShow(qsTr("Open a project during the show?"), qsTr("Show mode is on. Opening another project stops all the audio."), qsTr("Continue"), () => openDialog.open())
    }
    Shortcut {
        sequence: (AppSettings.shortcutsRevision, AppSettings.shortcut("preferences"))
        enabled: !AppSettings.capturing
        onActivated: preferences.openTab(1)
    }
    Act {
        action: "audioOutput"
        onActivated: preferences.openTab(0)
    }
    Act {
        action: "channelCount"
        onActivated: preferences.openTab(3)
    }
    Act {
        action: "addTrack"
        enabled: root.shortcutsOn && !ControlCommands.showMode
        onActivated: if (screen.item && screen.item.addTrack)
            screen.item.addTrack()
    }
    Act {
        action: "newFlow"
        enabled: root.shortcutsOn && !ControlCommands.showMode
        onActivated: if (screen.item && screen.item.newFlow)
            screen.item.newFlow()
    }
    Act {
        action: "masterMin"
        onActivated: ControlCommands.setMasterVolume(0)
    }
    Act {
        action: "panic"
        enabled: !AppSettings.capturing
        onActivated: ControlCommands.panic()
    }
    Act {
        action: "showMode"
        // No desde el editor de flujos: se perdería el borrador.
        enabled: root.shortcutsOn && !root.flowEditorOpen
        onActivated: root.toggleShowMode()
    }
    Act {
        action: "saveProject"
        onActivated: root.saveProject()
    }
    Act {
        action: "undo"
        enabled: root.shortcutsOn && !root.typing && !ControlCommands.showMode
        onActivated: ControlCommands.execute("undo")
    }
    Act {
        action: "redo"
        enabled: root.shortcutsOn && !root.typing && !ControlCommands.showMode
        onActivated: ControlCommands.execute("redo")
    }
    Act {
        action: "go"
        single: true
        onActivated: ControlCommands.go()
    }
    Act {
        action: "back"
        single: true
        onActivated: ControlCommands.back()
    }
    Act {
        action: "selectPrevChannel"
        single: true
        onActivated: ControlCommands.selectPreviousChannel()
    }
    Act {
        action: "selectNextChannel"
        single: true
        onActivated: ControlCommands.selectNextChannel()
    }
    Act {
        action: "playSelected"
        single: true
        onActivated: ControlCommands.togglePlay(ControlCommands.selectedChannel)
    }
    Act {
        action: "stopSelected"
        single: true
        onActivated: ControlCommands.stop(ControlCommands.selectedChannel)
    }
    Act {
        action: "fadeInSelected"
        single: true
        onActivated: ControlCommands.fadeIn(ControlCommands.selectedChannel)
    }
    Act {
        action: "fadeOutSelected"
        single: true
        onActivated: ControlCommands.fadeOut(ControlCommands.selectedChannel)
    }
    Act {
        action: "muteSelected"
        single: true
        onActivated: ControlCommands.toggleMute(ControlCommands.selectedChannel)
    }
    Act {
        action: "soloSelected"
        single: true
        onActivated: ControlCommands.toggleSolo(ControlCommands.selectedChannel)
    }
    Act {
        action: "volumeUpSelected"
        single: true
        onActivated: ControlCommands.nudgeVolumeDb(ControlCommands.selectedChannel, 1.0)
    }
    Act {
        action: "volumeDownSelected"
        single: true
        onActivated: ControlCommands.nudgeVolumeDb(ControlCommands.selectedChannel, -1.0)
    }

    // Borde y asas de redimensionado sin decoración del sistema.
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.color: Theme.borderActive
        visible: AppSettings.frameless && root.visibility !== Window.Maximized
        z: 1000
    }
    Repeater {
        model: AppSettings.frameless ? [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge] : []
        delegate: MouseArea {
            required property int modelData
            z: 1001
            readonly property bool vertical: modelData === Qt.LeftEdge || modelData === Qt.RightEdge
            x: modelData === Qt.RightEdge ? root.width - 5 : 0
            y: modelData === Qt.BottomEdge ? root.height - 5 : 0
            width: vertical ? 5 : root.width
            height: vertical ? root.height : 5
            cursorShape: vertical ? Qt.SizeHorCursor : Qt.SizeVerCursor
            onPressed: root.startSystemResize(modelData)
        }
    }
}
