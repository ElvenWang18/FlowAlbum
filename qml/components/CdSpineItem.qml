import QtQuick
import QtQuick.Effects

// Unified 3D physical CD entity powering BOTH the Bookshelf Spine view and the Flat Cover Grid view.
// Switching between "shelf" and "grid" keeps the exact same instances alive and smoothly rotates
// every album in unison around its left hinge axis (+72 deg <-> 0 deg) while gliding into place.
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
    property int itemIndex: 0
    property string viewMode: "shelf" // "shelf" | "grid"

    signal opened(var albumId)
    signal playRequested(var albumId)
    signal favoriteToggled(var albumId)
    signal shelfHoverChanged(bool hovered)

    readonly property bool isGrid: viewMode === "grid"
    readonly property bool hovered: hoverHandler.hovered
    readonly property bool shelfExpanded: !isGrid && hovered

    onShelfExpandedChanged: root.shelfHoverChanged(shelfExpanded)

    // Unified 0..1 rotation progress:
    //   0.0 = tucked spine on shelf (+72 deg cover, 0 deg front-facing spine)
    //   1.0 = flat front-facing cover (0 deg cover, -78 deg tucked side bevel)
    property real openProgress: (isGrid || shelfExpanded) ? 1.0 : 0.0
    Behavior on openProgress {
        NumberAnimation { duration: 400; easing.type: Easing.OutCubic }
    }

    // 0..1 morph between shelf mode and flat grid mode
    property real gridProgress: isGrid ? 1.0 : 0.0
    Behavior on gridProgress {
        NumberAnimation { duration: 380; easing.type: Easing.OutCubic }
    }

    // Fixed cover size in flat grid mode (172x172) so horizontal window resizing NEVER jitters/scales covers!
    readonly property int spineWidth: 32
    readonly property int shelfCoverSize: 184
    readonly property int gridCoverSize: 172
    readonly property real currentCoverSize: shelfCoverSize + (gridCoverSize - shelfCoverSize) * gridProgress

    width: isGrid ? gridCoverSize : Math.round(52 + openProgress * 154)
    height: isGrid ? (gridCoverSize + 46) : shelfCoverSize
    z: shelfExpanded ? 500 : (isGrid ? (hovered ? 40 : 10) : (10 + itemIndex))

    HoverHandler {
        id: hoverHandler
    }

    // Subtle, feathered contact shadow beneath the CD case in shelf mode (softly fades out in grid mode)
    Item {
        x: Math.round(6 + root.openProgress * 6)
        y: root.shelfCoverSize - 3
        width: Math.round(34 + root.openProgress * 140)
        height: 8
        opacity: (1.0 - root.gridProgress) * (0.34 + root.openProgress * 0.14)
        visible: opacity > 0.01

        Rectangle {
            id: softShadowCore
            anchors.centerIn: parent
            width: parent.width - 8
            height: 3
            radius: 1.5
            color: "#000000"
            visible: false
            layer.enabled: true
        }

        MultiEffect {
            anchors.fill: parent
            source: softShadowCore
            blurEnabled: true
            blurMax: 16
            blur: 0.85
        }
    }

    // Rigid 3D CD Case Assembly:
    // In grid mode, shifts left by spineWidth so the 0-deg square cover aligns cleanly at x = 0.
    // In shelf mode, hovers gently up by 5px when pulled forward.
    Item {
        id: caseAssembly
        x: -root.spineWidth * root.gridProgress - 18 * root.openProgress * (1.0 - root.gridProgress)
        y: -5 * root.openProgress * (1.0 - root.gridProgress)
        width: root.spineWidth + root.currentCoverSize
        height: root.currentCoverSize

        // =====================================================================
        // 1. FRONT HIGH-RESOLUTION COVER (hinged at left edge x = spineWidth)
        //    Positive +72 deg -> right edge retreats DEEP INTO screen (true perspective)
        //    0 deg            -> crisp flat square cover facing the viewer
        // =====================================================================
        Item {
            id: coverLeaf
            x: root.spineWidth
            y: 0
            width: root.currentCoverSize
            height: root.currentCoverSize
            scale: root.isGrid ? (coverClick.pressed ? 0.985 : (root.hovered ? 1.018 : 1.0)) : 1.0
            Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            transform: Rotation {
                origin.x: 0
                origin.y: coverLeaf.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: (1.0 - root.openProgress) * 72.0
            }

            Rectangle {
                id: coverMask
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                visible: false
                layer.enabled: true
            }

            Item {
                id: coverSource
                anchors.fill: parent
                visible: false
                layer.enabled: true

                Rectangle {
                    anchors.fill: parent
                    color: "#2C2C2E"

                    SvgIcon {
                        anchors.centerIn: parent
                        name: "music-note"
                        size: 38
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
                source: coverSource
                maskEnabled: true
                maskSource: coverMask
                shadowEnabled: root.shelfExpanded || (root.isGrid && root.hovered)
                shadowColor: "#66000000"
                shadowBlur: 0.55
                shadowVerticalOffset: 6
            }

            // Translucent jewel-case left hinge strip (visible on physical shelf, gently fades out in clean flat grid)
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 9
                radius: 2
                color: "#200E1015"
                opacity: 1.0 - root.gridProgress

                Rectangle {
                    anchors.left: parent.left; anchors.leftMargin: 1
                    anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: "#22FFFFFF"
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: "#3C000000"
                }
            }

            // Subtle acrylic diagonal sheen (shelf mode)
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                opacity: 1.0 - root.gridProgress * 0.85
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.00; color: "#12FFFFFF" }
                    GradientStop { position: 0.30; color: "#04FFFFFF" }
                    GradientStop { position: 0.60; color: "#00FFFFFF" }
                    GradientStop { position: 1.00; color: "#08000000" }
                }
            }

            // Realistic shelf depth back-light dimming when tucked at +72 deg
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                color: "#090A0D"
                opacity: (1.0 - root.openProgress) * 0.50
            }

            // Subtle crisp 1px rim
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                color: "transparent"
                border.width: 1
                border.color: root.hovered ? "#2AFFFFFF" : "#14FFFFFF"
            }

            MouseArea {
                id: coverClick
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.opened(root.albumId)
            }

            // Quick Play SVG button (bottom-left in grid like Apple Music, bottom-right in shelf)
            Rectangle {
                x: root.isGrid ? 10 : (parent.width - width - 10)
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 34
                height: 34
                radius: 17
                color: playBtnMouse.containsMouse ? "#FFFFFF" : "#EEFFFFFF"
                opacity: (root.hovered && root.openProgress > 0.55) ? 1.0 : 0.0
                scale: playBtnMouse.pressed ? 0.92 : 1.0
                visible: opacity > 0.02
                Behavior on opacity { NumberAnimation { duration: 180 } }
                Behavior on scale { NumberAnimation { duration: 100 } }

                SvgIcon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: 1
                    name: "play"
                    size: 15
                    color: "#141416"
                }

                MouseArea {
                    id: playBtnMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: function(mouse) {
                        mouse.accepted = true
                        root.playRequested(root.albumId)
                    }
                }
            }

            // Quick Favorite Star SVG button (opposite corner)
            Rectangle {
                x: root.isGrid ? (parent.width - width - 10) : 14
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 28
                height: 28
                radius: 14
                color: favMouse.containsMouse ? "#D818191D" : "#A6141518"
                border.width: 1
                border.color: "#22FFFFFF"
                opacity: (root.hovered && root.openProgress > 0.55) ? 1.0 : 0.0
                visible: opacity > 0.02
                Behavior on opacity { NumberAnimation { duration: 180 } }

                SvgIcon {
                    anchors.centerIn: parent
                    name: root.isFavorite ? "star-filled" : "star-outline"
                    size: 13
                    color: root.isFavorite ? "#F5C451" : "#ECECF0"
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

        // =====================================================================
        // 2. LEFT JEWEL-CASE SPINE (hinged at RIGHT edge origin.x = spineWidth)
        //    Rotates smoothly to -78 deg as cover opens; fades completely in flat grid
        // =====================================================================
        Item {
            id: spineFace
            x: 0
            y: 0
            width: root.spineWidth
            height: root.currentCoverSize
            opacity: 1.0 - root.gridProgress
            visible: opacity > 0.02

            transform: Rotation {
                origin.x: spineFace.width
                origin.y: spineFace.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: -root.openProgress * 78.0
            }

            Rectangle {
                anchors.fill: parent
                radius: 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.00; color: "#2D2F36" }
                    GradientStop { position: 0.24; color: "#24252A" }
                    GradientStop { position: 0.86; color: "#202126" }
                    GradientStop { position: 1.00; color: "#1C1D22" }
                }

                Rectangle {
                    anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: "#28FFFFFF"
                }
                Rectangle {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: "#22FFFFFF"
                }
                Rectangle {
                    anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: "#18FFFFFF"
                }

                // Top 3px album primary accent color bar
                Rectangle {
                    anchors.top: parent.top; anchors.topMargin: 1
                    anchors.left: parent.left; anchors.right: parent.right
                    height: 3
                    color: root.accentColor !== "" ? root.accentColor : "#6E7685"
                    opacity: 0.90
                }

                // Subtle jewel-case shell seam lines
                Rectangle {
                    anchors.top: parent.top; anchors.topMargin: 9
                    anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: "#14000000"
                }
                Rectangle {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 9
                    anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: "#1A000000"
                }

                // Centered vertical album title
                Item {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 15
                    anchors.bottomMargin: root.isFavorite ? 26 : 14
                    clip: true

                    Text {
                        anchors.centerIn: parent
                        width: parent.height
                        rotation: 90
                        text: root.title
                        color: "#D8DAE0"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }

                SvgIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 11
                    visible: root.isFavorite
                    name: "star-filled"
                    size: 10
                    color: "#F5C451"
                }

                // Side-shadow darkening as spine turns into 3D side bevel
                Rectangle {
                    anchors.fill: parent
                    radius: 2
                    color: "#08090C"
                    opacity: root.openProgress * 0.48
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.opened(root.albumId)
                }
            }
        }
    }

    // Minimalist Apple Music caption beneath the flat cover (smoothly fades in during grid mode)
    Column {
        x: 0
        y: root.gridCoverSize + 8
        width: root.gridCoverSize
        spacing: 2
        opacity: root.gridProgress
        visible: opacity > 0.02

        Row {
            width: parent.width
            spacing: 5

            Text {
                width: Math.min(implicitWidth, parent.width - (root.isFavorite ? 16 : 0))
                text: root.title
                color: "#F2F2F7"
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }

            SvgIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.isFavorite
                name: "star-filled"
                size: 10
                color: "#F5C451"
            }
        }

        Text {
            width: parent.width
            text: root.year > 0 ? (root.artist + " · " + root.year) : root.artist
            color: "#8E8E93"
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }
}
