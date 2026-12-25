import QtQuick
import QtQuick.Effects
import "../theme"

// CreamButton 2.0 — Bidirectional Floating Capsule Melt
//  - Fixed layout slot width (NEVER shoves neighboring buttons sideways!)
//  - Supports meltDirection: "down" (top titlebar/detail bar) or "up" (bottom PlayerBar)
//  - 450 ms calm hover delay, OutQuint floating pill expansion, theme-aware surfaceRaised fill,
//    and independent soft elevation shadow (zero layer.enabled flicker!).
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

    property string iconName: ""
    property string label: ""
    property int iconSize: 16
    property color iconColor: themeSpec ? themeSpec.iconDefault : "#B8BAC4"
    property color activeIconColor: themeSpec ? themeSpec.iconActive : "#FFFFFF"
    property bool active: false
    property bool enabledBtn: true
    property bool hasBadgeDot: false
    property color badgeColor: "#F5C451"

    property int baseWidth: 32
    property int baseHeight: 32
    property int meltedHeight: 56
    property string meltDirection: "down" // "down" | "up"

    // Optional shared group state: QtObject { property var meltedButton: null }
    property var groupState: null

    signal clicked()

    property bool melted: false

    readonly property bool meltUp: meltDirection === "up"
    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property bool isSqueezedNeighbor: groupState !== null &&
                                               groupState.meltedButton !== null &&
                                               groupState.meltedButton !== root
    readonly property int targetMeltedWidth: Math.max(68, Math.ceil(labelMetric.implicitWidth) + 22)

    // Strictly fixed layout slot — zero neighbor shifting!
    implicitWidth: baseWidth
    implicitHeight: baseHeight
    width: baseWidth
    height: baseHeight
    z: melted ? 220 : (btnMouse.containsMouse ? 20 : 1)
    opacity: enabledBtn ? 1.0 : 0.36

    onMeltedChanged: {
        if (!groupState) return
        if (melted) {
            groupState.meltedButton = root
        } else if (groupState.meltedButton === root) {
            groupState.meltedButton = null
        }
    }

    Component.onDestruction: {
        if (groupState && groupState.meltedButton === root) {
            groupState.meltedButton = null
        }
    }

    // Hidden metric for exact melted pill width
    Text {
        id: labelMetric
        visible: false
        text: root.label
        font.family: Theme.fontFamily
        font.pixelSize: 11
        font.weight: Font.Medium
    }

    Timer {
        id: meltTimer
        interval: 450
        repeat: false
        onTriggered: {
            if (btnMouse.containsMouse && !btnMouse.pressed && root.enabledBtn && root.label !== "") {
                root.melted = true
            }
        }
    }

    // Floating capsule body expanding smoothly downward or upward from the fixed slot
    Item {
        id: creamBody
        x: Math.round((root.baseWidth - width) * 0.5)
        y: root.meltUp ? (root.baseHeight - height) : 0
        width: root.melted ? root.targetMeltedWidth : root.baseWidth
        height: root.melted ? root.meltedHeight : root.baseHeight
        scale: btnMouse.pressed ? 0.93 : (root.isSqueezedNeighbor ? 0.95 : 1.0)
        transformOrigin: root.meltUp ? Item.Bottom : Item.Top

        Behavior on width {
            NumberAnimation {
                duration: root.melted ? 360 : 210
                easing.type: root.melted ? Easing.OutQuint : Easing.OutCubic
            }
        }
        Behavior on height {
            NumberAnimation {
                duration: root.melted ? 380 : 210
                easing.type: root.melted ? Easing.OutQuint : Easing.OutCubic
            }
        }
        Behavior on scale {
            NumberAnimation { duration: 190; easing.type: Easing.OutCubic }
        }

        // Independent smooth elevation drop shadow (zero layer.enabled toggle flicker!)
        Item {
            anchors.fill: parent
            anchors.margins: -20
            opacity: root.melted ? (root.lightSurface ? 0.42 : 0.72) : 0.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            Item {
                id: pillShadowStage
                anchors.fill: parent
                visible: false
                layer.enabled: true

                Rectangle {
                    x: 20
                    y: 20 + (root.meltUp ? 3 : 5)
                    width: creamBody.width
                    height: creamBody.height
                    radius: 11
                    color: root.themeSpec ? root.themeSpec.shadowColor : "#88000000"
                }
            }

            MultiEffect {
                anchors.fill: parent
                source: pillShadowStage
                blurEnabled: true
                blurMax: 20
                blur: 0.68
            }
        }

        // Main capsule surface
        Rectangle {
            id: bgShape
            anchors.fill: parent
            radius: root.melted ? 11 : 7
            color: root.melted
                   ? (root.themeSpec ? root.themeSpec.surfaceRaised : "#F624262E")
                   : (root.active
                      ? (root.lightSurface ? "#1A191A1E" : "#22FFFFFF")
                      : (btnMouse.containsMouse && root.enabledBtn
                         ? (root.themeSpec ? root.themeSpec.surfaceHover : "#18FFFFFF")
                         : "transparent"))
            border.width: root.melted || root.active ? 1 : 0
            border.color: root.melted
                          ? (root.themeSpec ? root.themeSpec.borderHighlight : "#2CFFFFFF")
                          : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF")

            Behavior on radius { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: 170 } }
        }

        // Icon stays anchored calmly in the original baseHeight slot (top when down, bottom when up)
        Item {
            x: 0
            y: root.meltUp ? (creamBody.height - root.baseHeight) : 0
            width: creamBody.width
            height: root.baseHeight

            SvgIcon {
                anchors.centerIn: parent
                name: root.iconName
                size: root.iconSize
                color: (root.active || root.melted || btnMouse.containsMouse)
                       ? root.activeIconColor
                       : root.iconColor
            }

            // Tiny restrained status dot when a filter/mode is active
            Rectangle {
                visible: root.hasBadgeDot && !root.melted
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                anchors.rightMargin: 5
                width: 5
                height: 5
                radius: 2.5
                color: root.badgeColor
            }
        }

        // Description label softly reveals in the melted zone (lower when down, upper when up)
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.meltUp
               ? (root.melted ? 7 : 12)
               : (creamBody.height - implicitHeight - (root.melted ? 7 : 12))
            width: Math.max(0, creamBody.width - 12)
            horizontalAlignment: Text.AlignHCenter
            text: root.label
            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
            elide: Text.ElideRight
            opacity: root.melted ? 1.0 : 0.0
            visible: opacity > 0.01

            Behavior on opacity { NumberAnimation { duration: root.melted ? 220 : 110; easing.type: Easing.OutCubic } }
            Behavior on y { NumberAnimation { duration: 280; easing.type: Easing.OutQuint } }
        }

        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: root.enabledBtn
            cursorShape: root.enabledBtn ? Qt.PointingHandCursor : Qt.ArrowCursor

            onEntered: {
                if (root.enabledBtn && root.label !== "") {
                    meltTimer.restart()
                }
            }
            onExited: {
                meltTimer.stop()
                root.melted = false
            }
            onPressed: {
                meltTimer.stop()
                root.melted = false
            }
            onClicked: root.clicked()
        }
    }
}
