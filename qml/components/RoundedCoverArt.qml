import QtQuick
import QtQuick.Effects

// Bulletproof rounded album artwork:
//  - Uses a VISIBLE artwork container with `layer.effect: MultiEffect` (Qt 6 recommended pattern)
//    so the SceneGraph ALWAYS repaints immediately on any source change, delayed cover download,
//    or hidden -> visible Hero transition — zero stale FBOs and zero detached texture providers!
Item {
    id: root

    property string sourceUrl: ""
    property real radius: 8
    property color fallbackColor: "#2C2C2E"
    property string fallbackIcon: "music-note"
    property int fallbackIconSize: 40
    property color fallbackIconColor: "#58FFFFFF"
    property int decodeSize: 512
    property bool shadowEnabled: false
    property color shadowColor: "#80000000"
    property real shadowBlur: 0.65
    property real shadowVerticalOffset: 10

    // Independent soft diffused elevation shadow behind the rounded cover
    Item {
        visible: root.shadowEnabled
        anchors.fill: parent
        anchors.margins: -42
        opacity: 0.58

        Rectangle {
            id: shadowCore
            x: 44
            y: 44 + root.shadowVerticalOffset * 0.55
            width: Math.max(0, root.width - 4)
            height: Math.max(0, root.height - 4)
            radius: root.radius
            color: root.shadowColor
            visible: false
            layer.enabled: true
        }

        MultiEffect {
            anchors.fill: parent
            source: shadowCore
            blurEnabled: true
            blurMax: 32
            blur: Math.min(0.85, root.shadowBlur)
        }
    }

    // Static rounded-corner mask (always layer.enabled: true)
    Rectangle {
        id: artMask
        anchors.fill: parent
        radius: root.radius
        color: "#FFFFFF"
        visible: false
        layer.enabled: true
    }

    // VISIBLE artwork surface masked cleanly via layer.effect
    Item {
        id: artSurface
        anchors.fill: parent
        layer.enabled: true
        layer.smooth: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: artMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        Rectangle {
            anchors.fill: parent
            color: root.fallbackColor

            SvgIcon {
                anchors.centerIn: parent
                name: root.fallbackIcon
                size: root.fallbackIconSize
                color: root.fallbackIconColor
                visible: artImg.status !== Image.Ready || root.sourceUrl === ""
            }
        }

        Image {
            id: artImg
            anchors.fill: parent
            source: root.sourceUrl
            fillMode: Image.PreserveAspectCrop
            asynchronous: false
            cache: false
            mipmap: true
            smooth: true
            sourceSize: Qt.size(root.decodeSize, root.decodeSize)
            visible: root.sourceUrl !== "" && status === Image.Ready
        }
    }
}
