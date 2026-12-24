import QtQuick
import QtQuick.Effects

Item {
    id: root

    property string name: ""
    property int size: 18
    property color color: "#F5F7FA"

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    Image {
        id: sourceSvg
        anchors.fill: parent
        source: root.name !== "" ? ("qrc:/icons/" + root.name + ".svg") : ""
        sourceSize: Qt.size(Math.max(24, root.size * 2), Math.max(24, root.size * 2))
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        visible: false
        layer.enabled: true
    }

    MultiEffect {
        anchors.fill: parent
        source: sourceSvg
        visible: root.name !== ""
        colorization: 1.0
        colorizationColor: Qt.rgba(root.color.r, root.color.g, root.color.b, 1.0)
        opacity: root.color.a
    }
}
