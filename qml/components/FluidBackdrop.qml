import QtQuick

Item {
    id: root

    property color color0: "#5A8AC6"
    property color color1: "#6E65B8"
    property color color2: "#9DC4F2"
    property color color3: "#161D2B"
    property bool playing: false
    property bool active: true
    property real intensity: 1.0

    property real _flowSpeed: playing ? 1.0 : 0.22
    Behavior on _flowSpeed { NumberAnimation { duration: 900; easing.type: Easing.InOutCubic } }

    property real _targetIntensity: playing ? intensity : (intensity * 0.78)
    Behavior on _targetIntensity { NumberAnimation { duration: 900; easing.type: Easing.InOutCubic } }

    readonly property bool _windowVisible: Window.window
                                           ? (Window.window.visible && Window.window.visibility !== Window.Minimized)
                                           : true

    // Fallback dark base while shader initializes
    Rectangle {
        anchors.fill: parent
        color: "#090B10"
    }

    ShaderEffect {
        id: fluidShader
        anchors.fill: parent

        property real uTime: 1.5
        property real uIntensity: root._targetIntensity
        property real uAspect: height > 0 ? (width / height) : 1.5

        property color uColor0: root.color0
        property color uColor1: root.color1
        property color uColor2: root.color2
        property color uColor3: root.color3

        Behavior on uColor0 { ColorAnimation { duration: 950; easing.type: Easing.InOutQuad } }
        Behavior on uColor1 { ColorAnimation { duration: 950; easing.type: Easing.InOutQuad } }
        Behavior on uColor2 { ColorAnimation { duration: 950; easing.type: Easing.InOutQuad } }
        Behavior on uColor3 { ColorAnimation { duration: 950; easing.type: Easing.InOutQuad } }

        fragmentShader: "qrc:/shaders/fluid_backdrop.frag.qsb"
    }

    FrameAnimation {
        running: root.active && root.visible && root._windowVisible
        onTriggered: {
            var dt = Math.min(frameTime, 0.05)
            fluidShader.uTime += dt * 0.55 * root._flowSpeed
        }
    }
}
