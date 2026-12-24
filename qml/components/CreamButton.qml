import QtQuick
import QtQuick.Effects

Item {
    id: root

    property string iconName: ""
    property string label: ""
    property int iconSize: 16
    property color iconColor: "#C8C8CE"
    property color activeIconColor: "#FFFFFF"
    property bool active: false
    property bool enabledBtn: true
    property bool hasBadgeDot: false
    property color badgeColor: "#F5C451"

    property int baseWidth: 32
    property int baseHeight: 32
    property int meltedHeight: 56

    // Optional shared group state: QtObject { property var meltedButton: null }
    // Allows sibling CreamButtons in the same Row to react with gentle squeeze elasticity.
    property var groupState: null

    signal clicked()

    property bool melted: false

    readonly property bool isSqueezedNeighbor: groupState !== null &&
                                               groupState.meltedButton !== null &&
                                               groupState.meltedButton !== root
    readonly property int targetMeltedWidth: Math.max(68, Math.ceil(labelMetric.implicitWidth) + 22)

    implicitWidth: melted ? targetMeltedWidth : baseWidth
    implicitHeight: baseHeight
    width: implicitWidth
    height: baseHeight
    z: melted ? 150 : 1
    opacity: enabledBtn ? 1.0 : 0.36

    Behavior on width {
        NumberAnimation {
            duration: root.melted ? 420 : 240
            easing.type: root.melted ? Easing.OutQuint : Easing.OutCubic
        }
    }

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

    // Hidden metric for exact melted width
    Text {
        id: labelMetric
        visible: false
        text: root.label
        font.pixelSize: 11
        font.weight: Font.Medium
    }

    Timer {
        id: meltTimer
        interval: 1500
        repeat: false
        onTriggered: {
            if (btnMouse.containsMouse && !btnMouse.pressed && root.enabledBtn && root.label !== "") {
                root.melted = true
            }
        }
    }

    // Visual body anchored strictly to top so the upper edge NEVER moves while the lower edge melts downward
    Item {
        id: creamBody
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: root.melted ? root.meltedHeight : root.baseHeight
        scale: btnMouse.pressed ? 0.93 : (root.isSqueezedNeighbor ? 0.94 : 1.0)
        transformOrigin: Item.Top

        Behavior on height {
            NumberAnimation {
                duration: root.melted ? 440 : 240
                easing.type: root.melted ? Easing.OutQuint : Easing.OutCubic
            }
        }
        Behavior on scale {
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
        }

        // Soft ambient shadow when melted open
        Rectangle {
            id: bgShape
            anchors.fill: parent
            radius: root.melted ? 11 : 7
            color: root.melted
                   ? "#F22B2D35"
                   : (root.active
                      ? "#24FFFFFF"
                      : (btnMouse.containsMouse && root.enabledBtn ? "#1AFFFFFF" : "transparent"))
            border.width: root.melted || root.active ? 1 : 0
            border.color: root.melted ? "#34FFFFFF" : "#22FFFFFF"

            Behavior on radius { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: 200 } }

            layer.enabled: root.melted
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: "#88000000"
                shadowBlur: 0.65
                shadowVerticalOffset: 6
            }
        }

        // Icon stays anchored calmly in the upper 32px slot
        Item {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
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

        // Description label softly reveals in the melted lower zone
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: root.melted ? 7 : 12
            width: Math.max(0, parent.width - 12)
            horizontalAlignment: Text.AlignHCenter
            text: root.label
            color: "#ECECF2"
            font.pixelSize: 11
            font.weight: Font.Medium
            elide: Text.ElideRight
            opacity: root.melted ? 1.0 : 0.0
            visible: opacity > 0.01

            Behavior on opacity { NumberAnimation { duration: root.melted ? 260 : 120; easing.type: Easing.OutCubic } }
            Behavior on anchors.bottomMargin { NumberAnimation { duration: 320; easing.type: Easing.OutQuint } }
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
