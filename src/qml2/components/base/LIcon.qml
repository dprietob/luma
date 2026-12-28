import QtQuick
import QtQuick.Shapes

// Icono vectorial de Icons (24×24) escalado a `size`, del color que se pida.
Item {
    id: icon
    property string path: ""
    property color color: Theme.text
    property int size: 16
    readonly property bool stroked: Icons.stroked.indexOf(icon.path) >= 0

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        preferredRendererType: Shape.CurveRenderer
        transform: Scale {
            xScale: icon.size / 24
            yScale: icon.size / 24
        }
        ShapePath {
            strokeColor: icon.stroked ? icon.color : "transparent"
            strokeWidth: icon.stroked ? 2 : 0
            fillColor: icon.stroked ? "transparent" : icon.color
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: icon.path
            }
        }
    }
}
