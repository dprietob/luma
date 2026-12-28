import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Luma

// Paquete del proyecto (.lumapkg): exportar el proyecto con todas sus pistas
// a un único archivo, o abrir uno en otro equipo. Muestra el progreso y
// permite cancelar.
Item {
    id: pkg

    signal finished(string text, bool error)

    property bool exporting: true
    property url packageUrl: ""

    function startExport() {
        exporting = true;
        // Propuesta: junto a la carpeta del proyecto, con su nombre.
        const dir = ProjectManager.projectPath.substring(0, ProjectManager.projectPath.lastIndexOf("/"));
        const parentDir = dir.substring(0, dir.lastIndexOf("/"));
        saveDialog.currentFolder = "file://" + encodeURI(parentDir);
        saveDialog.selectedFile = "file://" + encodeURI(parentDir + "/" + ProjectManager.projectName + ".lumapkg");
        saveDialog.open();
    }
    function startImport() {
        exporting = false;
        openDialog.open();
    }
    // Abre un paquete ya elegido (p. ej. desde «Abrir proyecto»).
    function importFile(url) {
        exporting = false;
        packageUrl = url;
        if (ProjectManager.packageProjectName(url).length === 0) {
            pkg.finished(qsTr("This file is not a Luma project package."), true);
            return;
        }
        destDialog.open();
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Package the project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "lumapkg"
        nameFilters: [qsTr("Luma project package (*.lumapkg)")]
        onAccepted: {
            if (ProjectManager.exportPackage(selectedFile))
                progress.open();
        }
    }
    FileDialog {
        id: openDialog
        title: qsTr("Open a project package")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Luma project package (*.lumapkg)"), qsTr("All files (*)")]
        onAccepted: pkg.importFile(selectedFile)
    }
    FolderDialog {
        id: destDialog
        title: qsTr("Where should the project be unpacked?")
        onAccepted: {
            if (ProjectManager.importPackage(pkg.packageUrl, selectedFolder))
                progress.open();
        }
    }

    LDialog {
        id: progress
        title: pkg.exporting ? qsTr("Packaging the project") : qsTr("Unpacking the project")
        message: pkg.exporting ? qsTr("Copying the project and all its tracks into the package. Tracks outside the project folder are included too.") : qsTr("Unpacking the project and its tracks. It will open when finished.")
        closePolicy: Popup.NoAutoClose
        showReject: false
        acceptText: qsTr("Cancel")
        onAccepted: ProjectManager.cancelPackage()

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.s2
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 8
                radius: 4
                color: Theme.raised
                border.color: Theme.border
                Rectangle {
                    width: parent.width * ProjectManager.packageProgress
                    height: parent.height
                    radius: 4
                    color: Theme.accent
                    Behavior on width {
                        NumberAnimation {
                            duration: 90
                        }
                    }
                }
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: Math.round(ProjectManager.packageProgress * 100) + " %"
                color: Theme.textSecondary
                font.family: Theme.monoFamily
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    Connections {
        target: ProjectManager
        function onPackageFinished(exported, ok, path, error) {
            progress.close();
            if (ok)
                pkg.finished(exported ? qsTr("Project packaged: %1").arg(path) : qsTr("Project unpacked and opened"), false);
            else if (error.length > 0)
                pkg.finished(error, true);
            else
                pkg.finished(exported ? qsTr("Packaging cancelled") : qsTr("Unpacking cancelled"), false);
        }
    }
}
