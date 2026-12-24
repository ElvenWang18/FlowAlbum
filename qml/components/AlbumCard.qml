import QtQuick
import QtQuick.Effects

Item {
    id: root

    required property var albumId
    required property string title
    required property string artist
    required property int year
    required property string coverUrl
    required property string accentColor
    required property bool isFavorite
    required property int trackCount

    signal opened(var albumId)
    signal playRequested(var albumId)
    signal favoriteToggled(var albumId)

    readonly property bool hovered: cardHover.hovered

    Column {
        anchors.fill: parent
        spacing: 8

        // Pure Apple Music borderless 6px-radius static square artwork
        Item {
            id: coverStage
            width: parent.width
            height: width

            HoverHandler { id: cardHover }

            Item {
                anchors.fill: parent
                scale: cardMouse.pressed ? 0.985 : 1.0
                Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                Rectangle {
                    id: coverMask
                    anchors.fill: parent
                    radius: 6
                    visible: false
                    layer.enabled: true
                }

                Item {
                    id: coverContent
                    anchors.fill: parent
                    visible: false
                    layer.enabled: true

                    // Flat charcoal fallback (zero blue/black gradient box)
                    Rectangle {
                        anchors.fill: parent
                        color: "#2C2C2E"

                        SvgIcon {
                            anchors.centerIn: parent
                            name: "music-note"
                            size: 40
                            color: "#58FFFFFF"
                            visible: root.coverUrl === ""
                        }
                    }

                    Image {
                        anchors.fill: parent
                        source: root.coverUrl
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        mipmap: true
                        smooth: true
                        sourceSize: Qt.size(384, 384)
                        visible: root.coverUrl !== ""
                    }
                }

                MultiEffect {
                    anchors.fill: parent
                    source: coverContent
                    maskEnabled: true
                    maskSource: coverMask
                }

                // Subtle hover scrim
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "#22000000"
                    opacity: root.hovered ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 160 } }
                }

                // Minimal 1px hairline
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "transparent"
                    border.width: 1
                    border.color: root.hovered ? "#28FFFFFF" : "#12FFFFFF"
                }

                MouseArea {
                    id: cardMouse
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.opened(root.albumId)
                }

                // Bottom-left quick play button on hover
                Rectangle {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 10
                    width: 34
                    height: 34
                    radius: 17
                    color: playMouse.containsMouse ? "#FFFFFF" : "#EBFFFFFF"
                    opacity: root.hovered ? 1.0 : 0.0
                    scale: root.hovered ? (playMouse.pressed ? 0.92 : 1.0) : 0.88
                    visible: opacity > 0.02
                    Behavior on opacity { NumberAnimation { duration: 160 } }
                    Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                    SvgIcon {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 1
                        name: "play"
                        size: 15
                        color: "#141416"
                    }

                    MouseArea {
                        id: playMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            mouse.accepted = true
                            root.playRequested(root.albumId)
                        }
                    }
                }

                // Bottom-right favorite star toggle
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 10
                    width: 30
                    height: 30
                    radius: 15
                    color: favMouse.containsMouse ? "#CC1C1C1F" : "#9E141417"
                    border.width: 1
                    border.color: root.isFavorite ? "#55F5C451" : "#22FFFFFF"
                    opacity: (root.isFavorite || root.hovered) ? 1.0 : 0.0
                    visible: opacity > 0.02
                    Behavior on opacity { NumberAnimation { duration: 160 } }

                    SvgIcon {
                        anchors.centerIn: parent
                        name: root.isFavorite ? "star-filled" : "star-outline"
                        size: 14
                        color: root.isFavorite ? "#F5C451" : "#E6E6EB"
                    }

                    MouseArea {
                        id: favMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            mouse.accepted = true
                            root.favoriteToggled(root.albumId)
                        }
                    }
                }
            }
        }

        // Restrained two-line caption directly on charcoal surface
        Column {
            width: parent.width
            spacing: 2

            Text {
                width: parent.width
                text: root.title
                color: "#F2F2F7"
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }

            Text {
                width: parent.width
                text: root.year > 0 ? (root.artist + "  ·  " + root.year) : root.artist
                color: "#8E8E93"
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }
    }
}
