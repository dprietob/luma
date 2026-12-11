import QtQuick
import QtQuick.Window

// Minimizar, maximizar y cerrar (solo con la ventana sin decoración).
Row {
    id: buttons
    spacing: 2
    LButton {
        variant: "tertiary"
        iconPath: Icons.minus
        accessibleName: qsTr("Minimize")
        onClicked: buttons.Window.window.showMinimized()
    }
    LButton {
        variant: "tertiary"
        iconPath: Icons.zoomFit
        accessibleName: qsTr("Maximize")
        onClicked: {
            const w = buttons.Window.window;
            w.visibility === Window.Maximized ? w.showNormal() : w.showMaximized();
        }
    }
    LButton {
        variant: "tertiary"
        iconPath: Icons.close
        accessibleName: qsTr("Close")
        onClicked: buttons.Window.window.close()
    }
}
