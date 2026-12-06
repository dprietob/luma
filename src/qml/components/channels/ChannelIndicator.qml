import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Estado de la pista del canal: vacía, cargando (parpadea), lista o en error
// (archivo que falta o que no se pudo decodificar).
Rectangle {
    id: indicator
    width: 8
    height: 8
    radius: width / 2
    Layout.alignment: Qt.AlignVCenter

    // Valores de AudioChannel::LoadState.
    readonly property int stateEmpty: 0
    readonly property int stateLoading: 1
    readonly property int stateReady: 2
    readonly property int stateError: 3

    property int loadState: stateEmpty
    property real loadProgress: 0
    property string trackName: ""

    color: {
        switch (indicator.loadState) {
        case indicator.stateLoading:
            return Theme.trackLoading;
        case indicator.stateReady:
            return Theme.trackLoaded;
        case indicator.stateError:
            return Theme.trackError;
        default:
            return Theme.trackEmpty;
        }
    }

    SequentialAnimation on opacity {
        running: indicator.loadState === indicator.stateLoading
        loops: Animation.Infinite
        alwaysRunToEnd: true
        NumberAnimation {
            to: 0.3
            duration: 400
        }
        NumberAnimation {
            to: 1.0
            duration: 400
        }
    }

    HoverHandler {
        id: hover
    }

    ToolTip.visible: hover.hovered && indicator.trackName.length > 0
    ToolTip.text: {
        switch (indicator.loadState) {
        case indicator.stateLoading:
            return qsTr("Loading %1%: %2").arg(Math.round(indicator.loadProgress * 100)).arg(indicator.trackName);
        case indicator.stateError:
            return qsTr("Unavailable: %1").arg(indicator.trackName);
        default:
            return indicator.trackName;
        }
    }
}
