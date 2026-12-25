import QtQuick
import QtQuick.Effects
import "../theme"

// Bulletproof rounded album artwork with zero-halo dual-layer optical shadow:
//  - Layer A (behind): Soft diffused ambient drop shadow (recessed 8% horizontally, -48px margins)
//  - Layer B (behind): Tight bottom contact shadow (recessed 10% horizontally, zero bleed above top edge)
//  - Layer C (front):  VISIBLE artwork container with `layer.effect: MultiEffect` mask so Qt 6 SceneGraph
//                      always repaints immediately on source changes, delayed downloads, or Hero flights.
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

    property string sourceUrl: ""
    property real radius: 8
    property color fallbackColor: (themeSpec && themeSpec.isLight) ? "#E4DFD6" : "#2C2C2E"
    property string fallbackIcon: "music-note"
    property int fallbackIconSize: 40
    property color fallbackIconColor: (themeSpec && themeSpec.isLight) ? "#66191A1E" : "#58FFFFFF"
    property int decodeSize: 512
    property bool shadowEnabled: false
    property color shadowColor: (themeSpec && themeSpec.isLight) ? "#54181612" : "#A8000000"
    property real shadowBlur: 0.65
    property real shadowVerticalOffset: 10

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)

    // 1. Soft diffused ambient drop shadow (1:1 padded stage — ZERO texture stretch or box clip!)
    Item {
        visible: root.shadowEnabled && root.width > 12 && root.height > 12
        anchors.fill: parent
        anchors.margins: -48
        opacity: root.lightSurface ? 0.28 : 0.52

        Item {
            id: ambientShadowStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                x: 48 + Math.round(root.width * 0.08)
                y: 48 + Math.round(root.height * 0.14 + root.shadowVerticalOffset * 0.85)
                width: Math.max(0, Math.round(root.width * 0.84))
                height: Math.max(0, Math.round(root.height * 0.86))
                radius: Math.max(2, root.radius + 2)
                color: root.shadowColor
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: ambientShadowStage
            blurEnabled: true
            blurMax: 42
            blur: Math.min(0.92, Math.max(0.35, root.shadowBlur))
        }
    }

    // 2. Tight bottom contact shadow (1:1 padded stage — strictly anchored low, zero top halo!)
    Item {
        visible: root.shadowEnabled && root.width > 12 && root.height > 12
        anchors.fill: parent
        anchors.margins: -28
        opacity: root.lightSurface ? 0.24 : 0.44

        Item {
            id: contactShadowStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                x: 28 + Math.round(root.width * 0.10)
                y: 28 + Math.round(root.height * 0.42 + root.shadowVerticalOffset * 0.42)
                width: Math.max(0, Math.round(root.width * 0.80))
                height: Math.max(0, Math.round(root.height * 0.58))
                radius: Math.max(2, root.radius)
                color: root.shadowColor
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: contactShadowStage
            blurEnabled: true
            blurMax: 18
            blur: 0.58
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
