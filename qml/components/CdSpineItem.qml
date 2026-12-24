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
    property int itemIndex: 0

    signal opened(var albumId)
    signal playRequested(var albumId)
    signal favoriteToggled(var albumId)

    readonly property bool expanded: hoverHandler.hovered

    // Single continuous 0..1 progress driving every 3D face, hinge angle, lighting & shadow in lockstep
    property real openProgress: expanded ? 1.0 : 0.0
    Behavior on openProgress {
        NumberAnimation { duration: 360; easing.type: Easing.OutCubic }
    }

    readonly property int spineWidth: 34
    readonly property int caseHeight: 188

    height: caseHeight
    width: Math.round(54 + openProgress * 156) // 54px collapsed -> 210px expanded
    z: openProgress > 0.05 ? 500 : (10 + itemIndex)

    HoverHandler {
        id: hoverHandler
    }

    // Grounded shelf Ambient Occlusion contact shadow beneath the CD case
    Rectangle {
        x: Math.round(2 + root.openProgress * 6)
        y: root.height - 4
        width: Math.round(44 + root.openProgress * 148)
        height: Math.round(7 + root.openProgress * 5)
        radius: height / 2
        color: "#000000"
        opacity: 0.48 + root.openProgress * 0.24
    }

    // Rigid 3D Jewel-Case Assembly (spine + cover rigidly locked at hinge x = spineWidth)
    Item {
        id: caseAssembly
        x: -22 * root.openProgress
        y: -6 * root.openProgress
        width: root.spineWidth + root.caseHeight
        height: root.caseHeight

        // =====================================================================
        // 1. FRONT HIGH-RESOLUTION COVER (188x188, hinged at left edge x = 34)
        //    Positive +72 deg rotates right edge DEEP INTO screen (z' = -x*sin(+72) < 0)
        //    -> True "far-smaller, near-larger" perspective, never pierces the shelf!
        // =====================================================================
        Item {
            id: coverLeaf
            x: root.spineWidth
            y: 0
            width: root.caseHeight
            height: root.caseHeight

            transform: Rotation {
                origin.x: 0
                origin.y: coverLeaf.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: (1.0 - root.openProgress) * 72.0
            }

            Rectangle {
                id: coverMask
                anchors.fill: parent
                radius: 4
                visible: false
                layer.enabled: true
            }

            Item {
                id: coverSource
                anchors.fill: parent
                visible: false
                layer.enabled: true

                // Flat charcoal fallback when artwork is missing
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
                source: coverSource
                maskEnabled: true
                maskSource: coverMask
                shadowEnabled: root.openProgress > 0.12
                shadowColor: "#A0000000"
                shadowBlur: 0.6
                shadowVerticalOffset: 10
            }

            // Translucent polycarbonate CD jewel-case left hinge tray strip (10px)
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 10
                radius: 2
                color: "#200E1015"

                // Subtle vertical acrylic ridge catch-light
                Rectangle {
                    anchors.left: parent.left
                    anchors.leftMargin: 1
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: "#24FFFFFF"
                }
                // Inner tray groove shadow
                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: "#44000000"
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: -1
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: "#1CFFFFFF"
                }
            }

            // Subtle diagonal jewel-case acrylic sheen
            Rectangle {
                anchors.fill: parent
                radius: 4
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.00; color: "#14FFFFFF" }
                    GradientStop { position: 0.28; color: "#05FFFFFF" }
                    GradientStop { position: 0.55; color: "#00FFFFFF" }
                    GradientStop { position: 1.00; color: "#0A000000" }
                }
            }

            // Realistic directional back-light falloff when tucked into shelf depth
            Rectangle {
                anchors.fill: parent
                radius: 4
                color: "#090A0D"
                opacity: (1.0 - root.openProgress) * 0.52
            }

            // Top acrylic case bevel specular edge + crisp 1px shell rim
            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: "#28FFFFFF"
                opacity: 0.45 + 0.55 * root.openProgress
            }
            Rectangle {
                anchors.fill: parent
                radius: 4
                color: "transparent"
                border.width: 1
                border.color: root.openProgress > 0.3 ? "#26FFFFFF" : "#16FFFFFF"
            }

            // Click anywhere on cover to open album detail
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.opened(root.albumId)
            }

            // Quick favorite star SVG (bottom-left on open)
            Rectangle {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 16
                anchors.bottomMargin: 10
                width: 30
                height: 30
                radius: 15
                color: favMouse.containsMouse ? "#D818191D" : "#A8141518"
                border.width: 1
                border.color: "#24FFFFFF"
                opacity: Math.max(0, (root.openProgress - 0.35) / 0.65)
                visible: opacity > 0.02

                SvgIcon {
                    anchors.centerIn: parent
                    name: root.isFavorite ? "star-filled" : "star-outline"
                    size: 14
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

            // Quick full-album play SVG (bottom-right on open)
            Rectangle {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                width: 36
                height: 36
                radius: 18
                color: playBtnMouse.containsMouse ? "#FFFFFF" : "#EEFFFFFF"
                opacity: Math.max(0, (root.openProgress - 0.35) / 0.65)
                scale: (0.86 + 0.14 * root.openProgress) * (playBtnMouse.pressed ? 0.92 : 1.0)
                visible: opacity > 0.02

                SvgIcon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: 1
                    name: "play"
                    size: 16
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
        }

        // =====================================================================
        // 2. LEFT JEWEL-CASE SPINE (34x188, hinged at RIGHT edge origin.x = 34)
        //    Negative -76 deg on open swings left edge INTO screen (dx < 0 => z' < 0)
        //    -> Leaves an authentic ~8px thick 3D side bevel attached to the open cover!
        // =====================================================================
        Item {
            id: spineFace
            x: 0
            y: 0
            width: root.spineWidth
            height: root.caseHeight

            transform: Rotation {
                origin.x: spineFace.width
                origin.y: spineFace.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: -root.openProgress * 76.0
            }

            // Subtle cylindrical metallic/charcoal spine surface
            Rectangle {
                anchors.fill: parent
                radius: 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.00; color: "#2E3037" }
                    GradientStop { position: 0.22; color: "#25262B" }
                    GradientStop { position: 0.85; color: "#212227" }
                    GradientStop { position: 1.00; color: "#1C1D22" }
                }

                // Left acrylic prism catch-light edge
                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: "#2CFFFFFF"
                }

                // Top bevel specular line
                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: "#24FFFFFF"
                }

                // Right hinge corner micro-highlight
                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: "#1CFFFFFF"
                }

                // Top 3px album primary accent color bar
                Rectangle {
                    anchors.top: parent.top
                    anchors.topMargin: 1
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 3
                    color: root.accentColor !== "" ? root.accentColor : "#6E7685"
                    opacity: 0.90
                }

                // Subtle top & bottom plastic jewel-case shell seam lines
                Rectangle {
                    anchors.top: parent.top
                    anchors.topMargin: 9
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: "#16000000"
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 9
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: "#1E000000"
                }

                // Clean vertical album title centered inside spine (generous safe margins)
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

                // Favorite gold star at bottom of spine
                SvgIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 11
                    visible: root.isFavorite
                    name: "star-filled"
                    size: 10
                    color: "#F5C451"
                }

                // Realistic side-shadow darkening as spine swings away into 3D side bevel
                Rectangle {
                    anchors.fill: parent
                    radius: 2
                    color: "#08090C"
                    opacity: root.openProgress * 0.46
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.opened(root.albumId)
                }
            }
        }
    }
}
