import QtQuick
import QtQuick.Effects

// Unified 3D physical CD entity powering BOTH the Bookshelf Spine view and the Flat Cover Grid view,
// as well as the dedicated Physical Optical Drive Disc slot with 4-stage insertion & reverse ejection.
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

    // V0.4 Physical CD, Hover Disc-Peek & Active-Playback Resting-Case properties
    property bool isPhysicalCd: false
    property int insertSequence: 0
    property bool ejecting: false
    property bool isRightNeighborOfHovered: false
    property real edgeShiftX: 0
    property bool isCurrentlyPlaying: false
    property bool isActivelyPlayingAudio: false
    property bool heroHidden: false

    signal opened(var albumId, var heroRect)
    signal playRequested(var albumId)
    signal favoriteToggled(var albumId)
    signal shelfHoverChanged(bool hovered)
    signal gridHoverChanged(bool hovered)

    function getHeroWindowRect() {
        var pt = coverLeaf.mapToItem(null, 0, 0)
        return { x: pt.x, y: pt.y, size: root.currentCoverSize }
    }

    function getHeroRectIn(targetItem) {
        var pt = coverLeaf.mapToItem(targetItem, 0, 0)
        return { x: pt.x, y: pt.y, size: root.currentCoverSize }
    }

    function emitOpenedWithOrigin() {
        root.opened(root.albumId, getHeroWindowRect())
    }

    readonly property bool isGrid: viewMode === "grid"
    readonly property bool rawHovered: isGrid ? gridHoverHandler.hovered : shelfHoverHandler.hovered
    readonly property bool shelfExpanded: !isGrid && (rawHovered || introForceFront || ejecting)

    // 45 ms debounce in grid mode so brushing across covers never jitters or flashes discs
    property bool gridHoveredDebounced: false
    Timer {
        id: gridHoverTimer
        interval: 45
        repeat: false
        onTriggered: {
            if (root.isGrid && gridHoverHandler.hovered && !root.ejecting) {
                root.gridHoveredDebounced = true
            }
        }
    }

    Connections {
        target: gridHoverHandler
        function onHoveredChanged() {
            if (!root.isGrid) return
            if (gridHoverHandler.hovered && !root.ejecting) {
                gridHoverTimer.restart()
            } else {
                gridHoverTimer.stop()
                root.gridHoveredDebounced = false
            }
        }
    }

    onIsGridChanged: {
        gridHoverTimer.stop()
        gridHoveredDebounced = false
        shelfCloseDelay.stop()
        shelfOpenGoal = false
    }

    onGridHoveredDebouncedChanged: root.gridHoverChanged(gridHoveredDebounced)

    // Anti-clipping gate for shelf mode: retract peeking disc BEFORE rotating cover back to +72 deg
    property bool shelfOpenGoal: false
    Timer {
        id: shelfCloseDelay
        interval: 105
        repeat: false
        onTriggered: {
            if (!root.shelfExpanded) {
                root.shelfOpenGoal = false
            }
        }
    }

    onShelfExpandedChanged: {
        root.shelfHoverChanged(shelfExpanded)
        if (shelfExpanded) {
            shelfCloseDelay.stop()
            shelfOpenGoal = true
        } else {
            shelfCloseDelay.restart()
        }
    }

    // 4-stage physical CD insertion animation state
    property bool introForceFront: false
    property real introOpacity: 1.0
    property real introOffsetY: 0.0
    property real introDiscSlide: 0.0
    property real caseRecoilY: 0.0
    property real metaReveal: 1.0

    function playInsertionRitual() {
        if (!isPhysicalCd) return
        insertRitualAnim.stop()
        introForceFront = true
        introOpacity = 0.0
        introOffsetY = 14.0
        introDiscSlide = 1.0
        caseRecoilY = 0.0
        metaReveal = 0.35
        insertRitualAnim.start()
    }

    onInsertSequenceChanged: {
        if (isPhysicalCd && insertSequence > 0) {
            playInsertionRitual()
        }
    }

    Component.onCompleted: {
        if (isPhysicalCd && insertSequence > 0) {
            playInsertionRitual()
        }
    }

    SequentialAnimation {
        id: insertRitualAnim

        // Stage 1: 3D jewel case materializes facing forward with disc ready on the right
        ParallelAnimation {
            NumberAnimation { target: root; property: "introOpacity"; from: 0.0; to: 1.0; duration: 260; easing.type: Easing.OutCubic }
            NumberAnimation { target: root; property: "introOffsetY"; from: 14.0; to: 0.0; duration: 280; easing.type: Easing.OutCubic }
        }

        // Stage 2: Metallic disc glides smoothly into the sleeve + tactile -2.5px bottom micro-recoil
        NumberAnimation { target: root; property: "introDiscSlide"; from: 1.0; to: 0.0; duration: 380; easing.type: Easing.OutCubic }
        SequentialAnimation {
            NumberAnimation { target: root; property: "caseRecoilY"; to: -2.5; duration: 75; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "caseRecoilY"; to: 0.0; duration: 135; easing.type: Easing.OutCubic }
        }

        // Stage 3: Cover metadata softly settles
        NumberAnimation { target: root; property: "metaReveal"; to: 1.0; duration: 240; easing.type: Easing.OutCubic }

        // Stage 4: Release front lock -> in shelf mode, gently turns back to +72 deg spine stance
        PauseAnimation { duration: 120 }
        ScriptAction { script: root.introForceFront = false }
    }

    // Unified 0..1 rotation progress:
    //   0.0 = tucked spine on shelf (+72 deg cover, 0 deg front-facing spine)
    //   1.0 = flat front-facing cover (0 deg cover, -78 deg tucked side bevel)
    property real openProgress: (isGrid || shelfOpenGoal || introForceFront || ejecting) ? 1.0 : 0.0
    Behavior on openProgress {
        NumberAnimation { duration: 380; easing.type: Easing.OutCubic }
    }

    // 0..1 morph between shelf mode and flat grid mode
    property real gridProgress: isGrid ? 1.0 : 0.0
    Behavior on gridProgress {
        NumberAnimation { duration: 380; easing.type: Easing.OutCubic }
    }

    // Hover / ritual disc peek progress (0 = tucked inside case, 1 = 44% exposed to the right)
    readonly property bool wantHoverDiscPeek: !ejecting && !introForceFront && (
                                                  (isGrid && gridHoveredDebounced) ||
                                                  (!isGrid && shelfExpanded && openProgress > 0.62)
                                              )
    property real hoverDiscProgress: wantHoverDiscPeek ? 1.0 : 0.0
    Behavior on hoverDiscProgress {
        NumberAnimation {
            duration: root.wantHoverDiscPeek ? 310 : 155
            easing.type: root.wantHoverDiscPeek ? Easing.OutCubic : Easing.InOutQuad
        }
    }

    property real ejectProgress: ejecting ? 1.0 : 0.0
    Behavior on ejectProgress {
        NumberAnimation { duration: 340; easing.type: Easing.InOutCubic }
    }

    readonly property real effectiveDiscSlide: Math.max(hoverDiscProgress, introDiscSlide, ejectProgress * 1.12)

    // Fixed cover size in flat grid mode (172x172) so horizontal window resizing NEVER jitters covers!
    readonly property int spineWidth: 32
    readonly property int shelfCoverSize: 184
    readonly property int gridCoverSize: 172
    readonly property real currentCoverSize: shelfCoverSize + (gridCoverSize - shelfCoverSize) * gridProgress
    readonly property real discDiameter: currentCoverSize * 0.915

    // Temporarily resting physical case state on the bookshelf while its disc plays in the deck:
    // stands subtly proud (-7px lifted, slightly turned forward 8 deg, gently elevated scale)
    readonly property bool restingOutOnShelf: root.isCurrentlyPlaying && !root.isGrid && !root.shelfExpanded && !root.introForceFront && !root.ejecting
    property real restingProgress: restingOutOnShelf ? 1.0 : 0.0
    Behavior on restingProgress {
        NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
    }

    // In shelf mode, expanded width reserves space for 44% peeking disc (~76px)
    width: isGrid ? gridCoverSize : Math.round(52 + openProgress * 226)
    height: isGrid ? (gridCoverSize + 46) : shelfCoverSize
    z: (shelfExpanded || gridHoveredDebounced || ejecting)
       ? 500
       : (isCurrentlyPlaying ? (220 + itemIndex) : (isGrid ? 10 : (10 + itemIndex)))

    // Depth-of-field recession for the immediate right neighbor when a flat grid card peeks its disc
    readonly property real neighborDimFactor: (isGrid && isRightNeighborOfHovered && !gridHoveredDebounced) ? 1.0 : 0.0
    opacity: root.heroHidden
             ? 0.0
             : Math.max(0.0, introOpacity * (1.0 - ejectProgress) * (1.0 - neighborDimFactor * 0.38))
    scale: (1.0 - neighborDimFactor * 0.025) * (1.0 + restingProgress * 0.028)
    Behavior on opacity { NumberAnimation { duration: root.heroHidden ? 70 : 220; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: 280; easing.type: Easing.OutCubic } }

    // Stable non-moving hover hit-box for flat grid mode (prevents hover flicker when cover shifts -12px left)
    Item {
        id: gridHitBox
        x: 0
        y: 0
        width: root.gridCoverSize
        height: root.gridCoverSize
        enabled: root.isGrid

        HoverHandler {
            id: gridHoverHandler
            enabled: root.isGrid
        }
    }

    // Shelf mode hover handler spans the expanding card
    HoverHandler {
        id: shelfHoverHandler
        enabled: !root.isGrid
    }

    // Subtle feathered contact shadow beneath the CD case in shelf mode
    Item {
        x: Math.round(6 + root.openProgress * 6 + root.edgeShiftX)
        y: root.shelfCoverSize - 3
        width: Math.round(34 + root.openProgress * 144)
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

    // Rigid 3D CD Case Assembly + Behind-Cover Optical Disc
    Item {
        id: caseAssembly
        // In grid mode: hover gently shifts card -12px left to give peeking disc visual breathing room
        readonly property real gridShiftLeft: (root.isGrid && root.gridHoveredDebounced) ? -12.0 : 0.0
        property real smoothGridShift: gridShiftLeft
        Behavior on smoothGridShift { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }

        x: -root.spineWidth * root.gridProgress
           - 16 * root.openProgress * (1.0 - root.gridProgress)
           + smoothGridShift
           + root.edgeShiftX * root.openProgress * (1.0 - root.gridProgress)
        y: -5 * root.openProgress * (1.0 - root.gridProgress)
           - 7 * root.restingProgress * (1.0 - root.gridProgress)
           + root.introOffsetY
           + root.caseRecoilY
           - root.ejectProgress * 16.0
        width: root.spineWidth + root.currentCoverSize
        height: root.currentCoverSize

        // =====================================================================
        // 0. STATIC OPTICAL METALLIC DISC (sits BEHIND coverLeaf, slides out 44% to the right)
        //    When this album is actively playing in the deck, renders as a delicate translucent
        //    "disc currently in deck" silhouette to reinforce the empty-case-resting metaphor!
        // =====================================================================
        OpticalDiscArt {
            id: peekingDisc
            z: 0
            discSize: root.discDiameter
            // Base centered behind cover; at slide=1.0, right edge protrudes 44% of disc diameter beyond cover right edge
            readonly property real hiddenX: root.spineWidth + (root.currentCoverSize - discSize) * 0.5
            readonly property real exposedX: root.spineWidth + root.currentCoverSize - discSize * 0.56
            x: hiddenX + (exposedX - hiddenX) * root.effectiveDiscSlide
            y: (root.currentCoverSize - discSize) * 0.5
            discRotation: (1.0 - root.effectiveDiscSlide) * -14.0
            sheenOpacity: root.isCurrentlyPlaying ? 0.10 : 0.24
            showShadow: root.effectiveDiscSlide > 0.08 && !root.isCurrentlyPlaying
            opacity: root.effectiveDiscSlide > 0.01
                     ? Math.min(1.0, root.effectiveDiscSlide * 2.2) * (root.isCurrentlyPlaying ? 0.34 : 1.0)
                     : 0.0
            visible: opacity > 0.01
        }

        // =====================================================================
        // 1. FRONT HIGH-RESOLUTION COVER (hinged at left edge x = spineWidth)
        // =====================================================================
        Item {
            id: coverLeaf
            z: 2
            x: root.spineWidth
            y: 0
            width: root.currentCoverSize
            height: root.currentCoverSize
            scale: root.isGrid ? (coverClick.pressed ? 0.985 : (root.gridHoveredDebounced ? 1.016 : 1.0)) : 1.0
            Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            transform: Rotation {
                origin.x: 0
                origin.y: coverLeaf.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: Math.max(0.0, (1.0 - root.openProgress) * 72.0 - root.restingProgress * 9.0)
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
                    color: root.isPhysicalCd ? "#242731" : "#2C2C2E"

                    SvgIcon {
                        anchors.centerIn: parent
                        name: root.isPhysicalCd ? "disc" : "music-note"
                        size: root.isPhysicalCd ? 44 : 38
                        color: root.isPhysicalCd ? "#76C8E2FF" : "#58FFFFFF"
                        visible: root.coverUrl === ""
                    }
                }

                Image {
                    id: coverImg
                    anchors.fill: parent
                    source: root.coverUrl
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: false
                    cache: false
                    mipmap: true
                    smooth: true
                    sourceSize: Qt.size(384, 384)
                    opacity: (root.coverUrl !== "" && status === Image.Ready) ? 1.0 : 0.0
                    onStatusChanged: {
                        if (status === Image.Ready) {
                            coverSource.layer.enabled = false
                            coverSource.layer.enabled = true
                        }
                    }
                }
            }

            MultiEffect {
                anchors.fill: parent
                source: coverSource
                maskEnabled: true
                maskSource: coverMask
                shadowEnabled: root.shelfExpanded || (root.isGrid && root.gridHoveredDebounced)
                shadowColor: "#66000000"
                shadowBlur: 0.55
                shadowVerticalOffset: 6
            }

            // Translucent jewel-case left hinge strip (visible on physical shelf, gently fades out in grid)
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

            // Subtle crisp 1px rim (warm accent halo when this album is currently playing in the deck)
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                color: "transparent"
                border.width: 1
                border.color: root.isCurrentlyPlaying
                              ? Qt.rgba(Qt.color(root.accentColor !== "" ? root.accentColor : "#8CC4FF").r,
                                        Qt.color(root.accentColor !== "" ? root.accentColor : "#8CC4FF").g,
                                        Qt.color(root.accentColor !== "" ? root.accentColor : "#8CC4FF").b,
                                        root.isActivelyPlayingAudio ? 0.62 : 0.34)
                              : ((root.rawHovered || root.isPhysicalCd) ? "#2EFFFFFF" : "#14FFFFFF")
            }

            // Minimalist 3-bar soundwave indicator on cover (visible when playing in grid or hovered shelf)
            Rectangle {
                visible: root.isCurrentlyPlaying && (root.isGrid || root.openProgress > 0.55) && !(root.isGrid && root.rawHovered)
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 10
                anchors.bottomMargin: 10
                width: 28
                height: 22
                radius: 11
                color: "#B8121318"
                border.width: 1
                border.color: "#28FFFFFF"

                Row {
                    anchors.centerIn: parent
                    spacing: 2.5

                    Repeater {
                        model: [
                            { low: 4, high: 11, dur: 460 },
                            { low: 6, high: 13, dur: 370 },
                            { low: 4, high: 10, dur: 520 }
                        ]
                        Rectangle {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            width: 2.5
                            radius: 1.25
                            height: root.isActivelyPlayingAudio ? modelData.high : 4
                            color: root.accentColor !== "" ? root.accentColor : "#FFFFFF"

                            SequentialAnimation on height {
                                running: root.isActivelyPlayingAudio && root.visible
                                loops: Animation.Infinite
                                NumberAnimation { to: modelData.low; duration: modelData.dur; easing.type: Easing.InOutSine }
                                NumberAnimation { to: modelData.high; duration: modelData.dur; easing.type: Easing.InOutSine }
                            }
                        }
                    }
                }
            }

            MouseArea {
                id: coverClick
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.emitOpenedWithOrigin()
            }

            // Quick Play SVG button
            Rectangle {
                x: root.isGrid ? 10 : (parent.width - width - 10)
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 34
                height: 34
                radius: 17
                color: playBtnMouse.containsMouse ? "#FFFFFF" : "#EEFFFFFF"
                opacity: (root.rawHovered && root.openProgress > 0.55) ? 1.0 : 0.0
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

            // Quick Favorite Star SVG button (hidden for transient physical CD)
            Rectangle {
                visible: !root.isPhysicalCd && opacity > 0.02
                x: root.isGrid ? (parent.width - width - 10) : 14
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 28
                height: 28
                radius: 14
                color: favMouse.containsMouse ? "#D818191D" : "#A6141518"
                border.width: 1
                border.color: "#22FFFFFF"
                opacity: (root.rawHovered && root.openProgress > 0.55) ? 1.0 : 0.0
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
        // =====================================================================
        Item {
            id: spineFace
            z: 3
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

                // Top 3px album primary accent color bar (gently breathes when this album's disc is playing!)
                Rectangle {
                    id: spineAccentBar
                    anchors.top: parent.top; anchors.topMargin: 1
                    anchors.left: parent.left; anchors.right: parent.right
                    height: root.isCurrentlyPlaying ? 4 : 3
                    color: root.accentColor !== "" ? root.accentColor : "#6E7685"
                    opacity: 0.90

                    SequentialAnimation on opacity {
                        running: root.isActivelyPlayingAudio && root.visible && !root.isGrid
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.52; duration: 1100; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1.00; duration: 1100; easing.type: Easing.InOutSine }
                    }
                }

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

                Item {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 15
                    anchors.bottomMargin: (root.isCurrentlyPlaying || root.isFavorite || root.isPhysicalCd) ? 28 : 14
                    clip: true

                    Text {
                        anchors.centerIn: parent
                        width: parent.height
                        rotation: 90
                        text: root.title
                        color: root.isCurrentlyPlaying ? "#FFFFFF" : "#D8DAE0"
                        font.pixelSize: 12
                        font.weight: root.isCurrentlyPlaying ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }

                // Minimalist 3-bar audio wave at bottom of spine when this case's disc is playing in the deck
                Row {
                    visible: root.isCurrentlyPlaying
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    height: 11
                    spacing: 2

                    Repeater {
                        model: [
                            { low: 3, high: 9,  dur: 480 },
                            { low: 5, high: 11, dur: 380 },
                            { low: 3, high: 8,  dur: 540 }
                        ]
                        Rectangle {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            width: 2
                            radius: 1
                            height: root.isActivelyPlayingAudio ? modelData.high : 3
                            color: root.accentColor !== "" ? root.accentColor : "#8CC4FF"

                            SequentialAnimation on height {
                                running: root.isActivelyPlayingAudio && root.visible && !root.isGrid
                                loops: Animation.Infinite
                                NumberAnimation { to: modelData.low; duration: modelData.dur; easing.type: Easing.InOutSine }
                                NumberAnimation { to: modelData.high; duration: modelData.dur; easing.type: Easing.InOutSine }
                            }
                        }
                    }
                }

                SvgIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 11
                    visible: !root.isCurrentlyPlaying && (root.isFavorite || root.isPhysicalCd)
                    name: root.isPhysicalCd ? "disc" : "star-filled"
                    size: 10
                    color: root.isPhysicalCd ? "#8CC4FF" : "#F5C451"
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 2
                    color: "#08090C"
                    opacity: root.openProgress * 0.48
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.emitOpenedWithOrigin()
                }
            }
        }
    }

    // Minimalist Apple Music caption beneath the flat cover
    Column {
        x: 0
        y: root.gridCoverSize + 8
        width: root.gridCoverSize
        spacing: 2
        opacity: root.gridProgress * root.metaReveal
        visible: opacity > 0.02

        Row {
            width: parent.width
            spacing: 5

            Text {
                width: Math.min(implicitWidth, parent.width - ((root.isFavorite || root.isPhysicalCd) ? 16 : 0))
                text: root.title
                color: "#F2F2F7"
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }

            SvgIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.isFavorite || root.isPhysicalCd
                name: root.isPhysicalCd ? "disc" : "star-filled"
                size: 10
                color: root.isPhysicalCd ? "#8CC4FF" : "#F5C451"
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
