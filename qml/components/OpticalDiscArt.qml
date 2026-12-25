import QtQuick
import QtQuick.Effects

// Physically decoupled optical CD renderer:
//  - Base brushed titanium-silver disc (cd-disc-art.svg) rotates ONLY with explicit discRotation
//    (e.g. subtle -7 deg/track wheel follow in detail view). NEVER spins continuously during playback.
//  - Top fixed oblique specular sheen stays locked to room lighting and uses the hollow disc alpha
//    as a clean mask so the center spindle hole remains 100% transparent.
Item {
    id: root

    property real discSize: 220
    property real discRotation: 0
    property real sheenOpacity: 0.24
    property bool showShadow: true
    property real shadowOffsetX: 2
    property real shadowOffsetY: 8

    width: discSize
    height: discSize

    // Base rotating metallic disc (hollow center via fill-rule="evenodd" in cd-disc-art.svg)
    Image {
        id: discBase
        anchors.fill: parent
        source: "qrc:/icons/cd-disc-art.svg"
        sourceSize: Qt.size(512, 512)
        smooth: true
        mipmap: true
        antialiasing: true
        rotation: root.discRotation
        transformOrigin: Item.Center

        layer.enabled: root.showShadow
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: "#78000000"
            shadowBlur: 0.58
            shadowHorizontalOffset: root.shadowOffsetX
            shadowVerticalOffset: root.shadowOffsetY
        }
    }

    // Fixed room-light mask (never rotates, preserves hollow spindle hole)
    Image {
        id: fixedMaskSource
        anchors.fill: parent
        source: "qrc:/icons/cd-disc-art.svg"
        sourceSize: Qt.size(256, 256)
        visible: false
        layer.enabled: true
    }

    // Decoupled static diagonal ambient sheen (subtle architectural studio reflection)
    Item {
        id: fixedSheenSource
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.centerIn: parent
            width: parent.width * 1.42
            height: parent.height * 1.42
            rotation: -36
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.00; color: "#00FFFFFF" }
                GradientStop { position: 0.26; color: "#14DCE8FF" }
                GradientStop { position: 0.36; color: "#42FFFFFF" }
                GradientStop { position: 0.45; color: "#08FFFFFF" }
                GradientStop { position: 0.68; color: "#00FFFFFF" }
                GradientStop { position: 0.78; color: "#22FFE4C4" }
                GradientStop { position: 0.86; color: "#00FFFFFF" }
                GradientStop { position: 1.00; color: "#00FFFFFF" }
            }
        }
    }

    MultiEffect {
        anchors.fill: parent
        source: fixedSheenSource
        maskEnabled: true
        maskSource: fixedMaskSource
        opacity: root.sheenOpacity
        visible: root.sheenOpacity > 0.005
    }
}
