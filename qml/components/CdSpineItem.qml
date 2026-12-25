import QtQuick
import QtQuick.Effects
import "../theme"

// Unified 3D physical CD entity powering BOTH the Bookshelf Spine view and the Flat Cover Grid view,
// as well as the dedicated Physical Optical Drive Disc slot with 4-stage insertion & reverse ejection.
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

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

    // Physical CD, Hover Disc-Peek & Active-Playback Resting-Case properties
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

    function smoothstep(edge0, edge1, x) {
        var t = Math.max(0.0, Math.min(1.0, (x - edge0) / (edge1 - edge0)))
        return t * t * (3.0 - 2.0 * t)
    }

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

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property color resolvedAccent: accentColor !== "" ? accentColor : (themeSpec ? themeSpec.accentSoft : "#8CC4FF")

    readonly property bool isGrid: viewMode === "grid"
    readonly property bool rawHovered: isGrid ? gridHoverHandler.hovered : shelfHoverHandler.hovered

    // 55 ms shelf hover debounce (eliminates jitter when brushing across a row of spines!)
    property bool shelfHoveredDebounced: false
    Timer {
        id: shelfHoverTimer
        interval: 55
        repeat: false
        onTriggered: {
            if (!root.isGrid && shelfHoverHandler.hovered && !root.ejecting) {
                root.shelfHoveredDebounced = true
            }
        }
    }

    Connections {
        target: shelfHoverHandler
        function onHoveredChanged() {
            if (root.isGrid) return
            if (shelfHoverHandler.hovered && !root.ejecting) {
                shelfHoverTimer.restart()
            } else {
                shelfHoverTimer.stop()
                root.shelfHoveredDebounced = false
            }
        }
    }

    readonly property bool shelfExpanded: !isGrid && (shelfHoveredDebounced || introForceFront || ejecting)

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
        shelfHoverTimer.stop()
        shelfHoveredDebounced = false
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
        interval: 115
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

        ParallelAnimation {
            NumberAnimation { target: root; property: "introOpacity"; from: 0.0; to: 1.0; duration: 260; easing.type: Easing.OutCubic }
            NumberAnimation { target: root; property: "introOffsetY"; from: 14.0; to: 0.0; duration: 280; easing.type: Easing.OutCubic }
        }

        NumberAnimation { target: root; property: "introDiscSlide"; from: 1.0; to: 0.0; duration: 380; easing.type: Easing.OutCubic }
        SequentialAnimation {
            NumberAnimation { target: root; property: "caseRecoilY"; to: -2.5; duration: 75; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "caseRecoilY"; to: 0.0; duration: 135; easing.type: Easing.OutCubic }
        }

        NumberAnimation { target: root; property: "metaReveal"; to: 1.0; duration: 240; easing.type: Easing.OutCubic }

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

    // Continuous disc peek mapping in shelf mode: smoothstep(0.32..0.96, openProgress)
    // gated smoothly on hover exit so disc retracts cleanly before the cover swings shut.
    property real shelfPeekGate: (!isGrid && shelfExpanded && !ejecting && !introForceFront) ? 1.0 : 0.0
    Behavior on shelfPeekGate {
        NumberAnimation {
            duration: root.shelfExpanded ? 160 : 140
            easing.type: Easing.InOutCubic
        }
    }
    readonly property real shelfContinuousDiscPeek: smoothstep(0.32, 0.96, openProgress) * shelfPeekGate

    // Grid mode disc peek progress
    property real gridDiscProgress: (isGrid && gridHoveredDebounced && !ejecting && !introForceFront) ? 1.0 : 0.0
    Behavior on gridDiscProgress {
        NumberAnimation {
            duration: root.gridHoveredDebounced ? 310 : 155
            easing.type: root.gridHoveredDebounced ? Easing.OutCubic : Easing.InOutQuad
        }
    }

    property real ejectProgress: ejecting ? 1.0 : 0.0
    Behavior on ejectProgress {
        NumberAnimation { duration: 340; easing.type: Easing.InOutCubic }
    }

    readonly property real effectiveDiscSlide: Math.max(
                                                   isGrid ? gridDiscProgress : shelfContinuousDiscPeek,
                                                   introDiscSlide,
                                                   ejectProgress * 1.12
                                               )

    // Fixed cover size in flat grid mode (172x172) so horizontal window resizing NEVER jitters covers!
    readonly property int spineWidth: 32
    readonly property int shelfCoverSize: 184
    readonly property int gridCoverSize: 172
    readonly property real currentCoverSize: shelfCoverSize + (gridCoverSize - shelfCoverSize) * gridProgress
    readonly property real discDiameter: currentCoverSize * 0.915

    // Temporarily resting physical case state on the bookshelf while its disc plays in the deck:
    // stands subtly proud vertically (-7px lifted) WITHOUT twisting into neighbors or breaking z-order!
    readonly property bool restingOutOnShelf: root.isCurrentlyPlaying && !root.isGrid && !root.shelfExpanded && !root.introForceFront && !root.ejecting
    property real restingProgress: restingOutOnShelf ? 1.0 : 0.0
    Behavior on restingProgress {
        NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
    }

    // In shelf mode, expanded width reserves space for 44% peeking disc (~76px)
    width: isGrid ? gridCoverSize : Math.round(52 + openProgress * 226)
    height: isGrid ? (gridCoverSize + 46) : shelfCoverSize
    // Strictly preserve natural left-to-right bookshelf painter's order unless hovered/ejecting
    // so a playing album NEVER overlaps or buries the spine immediately to its right!
    z: (shelfExpanded || gridHoveredDebounced || ejecting)
       ? 500
       : (isGrid ? 10 : (10 + itemIndex))

    // Depth-of-field recession for the immediate right neighbor when a flat grid card peeks its disc
    readonly property real neighborDimFactor: (isGrid && isRightNeighborOfHovered && !gridHoveredDebounced) ? 1.0 : 0.0
    opacity: root.heroHidden
             ? 0.0
             : Math.max(0.0, introOpacity * (1.0 - ejectProgress) * (1.0 - neighborDimFactor * 0.38))
    scale: 1.0 - neighborDimFactor * 0.025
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

    // =========================================================================
    // AMBIENT SHELF BOUNCE LIGHT (generously padded so blur fades to 0 with zero edge clip)
    // =========================================================================
    Item {
        id: shelfBounceGlow
        visible: !root.isGrid && root.isCurrentlyPlaying && opacity > 0.01
        x: Math.round(-48 + root.edgeShiftX * root.openProgress)
        y: root.shelfCoverSize - 40
        width: Math.round(144 + root.openProgress * 124)
        height: 86
        opacity: (1.0 - root.gridProgress) * (root.lightSurface ? 0.24 : 0.40)

        property real breath: 1.0
        SequentialAnimation on breath {
            running: root.isActivelyPlayingAudio && root.visible && !root.isGrid
            loops: Animation.Infinite
            NumberAnimation { to: 0.62; duration: 1500; easing.type: Easing.InOutSine }
            NumberAnimation { to: 1.00; duration: 1500; easing.type: Easing.InOutSine }
        }

        Item {
            id: bounceStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                anchors.centerIn: parent
                width: Math.max(24, parent.width - 102)
                height: 6
                radius: 3
                color: root.resolvedAccent
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: bounceStage
            blurEnabled: true
            blurMax: 24
            blur: 0.85
            opacity: shelfBounceGlow.breath
        }
    }

    // =========================================================================
    // EXPANDED 28px FEATHERED CONTACT SHADOW + 2px SHELF MICRO-REFLECTION
    // =========================================================================
    Item {
        x: Math.round(-8 + root.openProgress * 4 + root.edgeShiftX * root.openProgress)
        y: root.shelfCoverSize - 10
        width: Math.round(62 + root.openProgress * 168)
        height: 28
        opacity: (1.0 - root.gridProgress) * (root.lightSurface ? (0.22 + root.openProgress * 0.10) : (0.44 + root.openProgress * 0.16))
        visible: opacity > 0.01

        Item {
            id: softShadowStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                anchors.centerIn: parent
                width: Math.max(16, parent.width - 28)
                height: 6
                radius: 3
                color: root.lightSurface ? "#52191612" : "#000000"
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: softShadowStage
            blurEnabled: true
            blurMax: 24
            blur: 0.88
        }
    }

    // Subtle 2px shelf micro-reflection sliver right under the resting jewel case
    Rectangle {
        x: Math.round(4 + root.openProgress * 8 + root.edgeShiftX * root.openProgress)
        y: root.shelfCoverSize + 1
        width: Math.round(30 + root.openProgress * 150)
        height: 2
        radius: 1
        opacity: (1.0 - root.gridProgress) * (root.isCurrentlyPlaying ? 0.28 : (root.lightSurface ? 0.10 : 0.14))
        visible: opacity > 0.01
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: "transparent" }
            GradientStop { position: 0.25; color: root.isCurrentlyPlaying ? root.resolvedAccent : (root.lightSurface ? "#FFFFFF" : "#D4D8E2") }
            GradientStop { position: 0.75; color: root.isCurrentlyPlaying ? root.resolvedAccent : (root.lightSurface ? "#FFFFFF" : "#D4D8E2") }
            GradientStop { position: 1.00; color: "transparent" }
        }
    }

    // Rigid 3D CD Case Assembly + Behind-Cover Optical Disc
    Item {
        id: caseAssembly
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
        // =====================================================================
        OpticalDiscArt {
            id: peekingDisc
            z: 0
            discSize: root.discDiameter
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
                angle: Math.max(0.0, (1.0 - root.openProgress) * 72.0)
            }

            RoundedCoverArt {
                anchors.fill: parent
                themeSpec: root.themeSpec
                sourceUrl: root.coverUrl
                radius: 4 + 2 * root.gridProgress
                fallbackColor: root.isPhysicalCd
                               ? (root.lightSurface ? "#DCE2EC" : "#242731")
                               : (root.lightSurface ? "#E4DFD6" : "#2C2C2E")
                fallbackIcon: root.isPhysicalCd ? "disc" : "music-note"
                fallbackIconSize: root.isPhysicalCd ? 44 : 38
                fallbackIconColor: root.isPhysicalCd
                                   ? (root.lightSurface ? "#78326090" : "#76C8E2FF")
                                   : (root.lightSurface ? "#5A191A1E" : "#58FFFFFF")
                decodeSize: 384
                shadowEnabled: root.shelfExpanded || (root.isGrid && root.gridHoveredDebounced)
                shadowBlur: 0.56
                shadowVerticalOffset: 8
            }

            // Polycarbonate jewel-case left hinge strip with subtle molded acrylic ridges
            Item {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 11
                opacity: 1.0 - root.gridProgress
                visible: opacity > 0.01

                Rectangle {
                    anchors.fill: parent
                    radius: 2
                    color: root.lightSurface ? "#1A181A20" : "#260E1015"
                }

                // 3 crisp vertical molded acrylic micro-ridges
                Repeater {
                    model: [2, 5, 8]
                    Item {
                        required property int modelData
                        x: modelData
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.topMargin: 2
                        anchors.bottomMargin: 2
                        width: 2

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: root.lightSurface ? "#34FFFFFF" : "#22FFFFFF"
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: root.lightSurface ? "#18000000" : "#30000000"
                        }
                    }
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: root.lightSurface ? "#22000000" : "#44000000"
                }
            }

            // Dynamic diagonal specular sheen sweep as the jewel case rotates open
            Item {
                anchors.fill: parent
                clip: true
                opacity: (1.0 - root.gridProgress * 0.88)
                visible: opacity > 0.01

                // Ambient static glass tint
                Rectangle {
                    anchors.fill: parent
                    radius: 4 + 2 * root.gridProgress
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.00; color: "#12FFFFFF" }
                        GradientStop { position: 0.28; color: "#04FFFFFF" }
                        GradientStop { position: 0.65; color: "#00FFFFFF" }
                        GradientStop { position: 1.00; color: "#08000000" }
                    }
                }

                // Sweeping diagonal specular reflection driven continuously by openProgress
                Rectangle {
                    readonly property real sweepPeak: Math.sin(root.openProgress * Math.PI)
                    x: -parent.width * 0.65 + root.openProgress * (parent.width * 1.45)
                    y: -parent.height * 0.35
                    width: parent.width * 0.42
                    height: parent.height * 1.75
                    rotation: 24
                    opacity: 0.06 + sweepPeak * 0.24
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.00; color: "#00FFFFFF" }
                        GradientStop { position: 0.46; color: "#50FFFFFF" }
                        GradientStop { position: 0.56; color: "#68FFFFFF" }
                        GradientStop { position: 1.00; color: "#00FFFFFF" }
                    }
                }
            }

            // Realistic shelf depth back-light dimming when tucked at +72 deg
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                color: root.lightSurface ? "#2C2824" : "#090A0D"
                opacity: (1.0 - root.openProgress) * (root.lightSurface ? 0.22 : 0.48)
            }

            // Subtle crisp 1px rim (warm accent halo when this album is currently playing in the deck)
            Rectangle {
                anchors.fill: parent
                radius: 4 + 2 * root.gridProgress
                color: "transparent"
                border.width: 1
                border.color: root.isCurrentlyPlaying
                              ? Theme.withAlpha(root.resolvedAccent, root.isActivelyPlayingAudio ? 0.65 : 0.36)
                              : ((root.rawHovered || root.isPhysicalCd)
                                 ? (root.lightSurface ? "#36191A1E" : "#30FFFFFF")
                                 : (root.lightSurface ? "#18191A1E" : "#14FFFFFF"))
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
                            color: root.resolvedAccent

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

            // Refined Frosted Quick Play SVG Capsule (protects dark artwork instead of glaring white circle!)
            Rectangle {
                x: root.isGrid ? 10 : (parent.width - width - 10)
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 34
                height: 34
                radius: 17
                color: playBtnMouse.containsMouse
                       ? (root.lightSurface ? "#F5FFFFFF" : "#DE22242C")
                       : (root.lightSurface ? "#DCFAF8F4" : "#B815171C")
                border.width: 1
                border.color: playBtnMouse.containsMouse
                              ? (root.lightSurface ? "#36191A1E" : "#56FFFFFF")
                              : (root.lightSurface ? "#22191A1E" : "#34FFFFFF")
                opacity: (root.rawHovered && root.openProgress > 0.55) ? 1.0 : 0.0
                scale: playBtnMouse.pressed ? 0.91 : (playBtnMouse.containsMouse ? 1.04 : 1.0)
                visible: opacity > 0.02
                Behavior on opacity { NumberAnimation { duration: 170 } }
                Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: 140 } }

                SvgIcon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: 1
                    name: "play"
                    size: 14
                    color: root.lightSurface ? "#191A1E" : "#F5F5F8"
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

            // Refined Frosted Quick Favorite Star SVG Capsule (hidden for transient physical CD)
            Rectangle {
                visible: !root.isPhysicalCd && opacity > 0.02
                x: root.isGrid ? (parent.width - width - 10) : 14
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: 30
                height: 30
                radius: 15
                color: favMouse.containsMouse
                       ? (root.lightSurface ? "#F4FFFFFF" : "#DC20222A")
                       : (root.lightSurface ? "#D4FAF8F4" : "#AE14151A")
                border.width: 1
                border.color: root.lightSurface ? "#20191A1E" : "#2EFFFFFF"
                opacity: (root.rawHovered && root.openProgress > 0.55) ? 1.0 : 0.0
                scale: favMouse.pressed ? 0.91 : 1.0
                Behavior on opacity { NumberAnimation { duration: 170 } }
                Behavior on scale { NumberAnimation { duration: 100 } }

                SvgIcon {
                    anchors.centerIn: parent
                    name: root.isFavorite ? "star-filled" : "star-outline"
                    size: 13
                    color: root.isFavorite
                           ? "#F5C451"
                           : (root.lightSurface ? "#282A30" : "#ECECF0")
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
                    GradientStop { position: 0.00; color: root.lightSurface ? "#F0ECE4" : "#2D2F36" }
                    GradientStop { position: 0.24; color: root.lightSurface ? "#E7E2D8" : "#24252A" }
                    GradientStop { position: 0.86; color: root.lightSurface ? "#DDD7CC" : "#202126" }
                    GradientStop { position: 1.00; color: root.lightSurface ? "#D3CCC0" : "#1C1D22" }
                }

                Rectangle {
                    anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: root.lightSurface ? "#90FFFFFF" : "#28FFFFFF"
                }
                Rectangle {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: root.lightSurface ? "#80FFFFFF" : "#22FFFFFF"
                }
                Rectangle {
                    anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 1; color: root.lightSurface ? "#22191A1E" : "#18FFFFFF"
                }

                // Top catalog accent bar (gently breathes when this album's disc is playing!)
                Rectangle {
                    id: spineAccentBar
                    anchors.top: parent.top; anchors.topMargin: 1
                    anchors.left: parent.left; anchors.right: parent.right
                    height: root.isCurrentlyPlaying ? 4 : 3
                    color: root.resolvedAccent
                    opacity: 0.92

                    SequentialAnimation on opacity {
                        running: root.isActivelyPlayingAudio && root.visible && !root.isGrid
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.52; duration: 1100; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1.00; duration: 1100; easing.type: Easing.InOutSine }
                    }
                }

                // Subtle top & bottom catalog groove lines
                Rectangle {
                    anchors.top: parent.top; anchors.topMargin: 9
                    anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: root.lightSurface ? "#14191A1E" : "#14000000"
                }
                Rectangle {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 9
                    anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: root.lightSurface ? "#14191A1E" : "#1A000000"
                }

                // Tiny favorite / physical disc dot near top below groove (never crowds bottom year!)
                SvgIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 13
                    visible: !root.isCurrentlyPlaying && (root.isFavorite || root.isPhysicalCd)
                    name: root.isPhysicalCd ? "disc" : "star-filled"
                    size: 9
                    color: root.isPhysicalCd ? (root.lightSurface ? "#2B5B84" : "#8CC4FF") : "#E5AE32"
                }

                // Refined catalog spine title
                Item {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: (!root.isCurrentlyPlaying && (root.isFavorite || root.isPhysicalCd)) ? 26 : 15
                    anchors.bottomMargin: (root.isCurrentlyPlaying || root.year > 0) ? 28 : 14
                    clip: true

                    Text {
                        anchors.centerIn: parent
                        width: parent.height
                        rotation: 90
                        text: root.title
                        color: root.isCurrentlyPlaying
                               ? (root.lightSurface ? "#141518" : "#FFFFFF")
                               : (root.lightSurface ? "#2A2C33" : "#D8DAE0")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: root.isCurrentlyPlaying ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }

                // Subtle 9px catalog year at bottom when NOT playing
                Text {
                    visible: !root.isCurrentlyPlaying && root.year > 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    text: root.year.toString()
                    color: root.lightSurface ? "#6E7078" : "#7E828E"
                    font.family: Theme.fontFamily
                    font.pixelSize: 9
                    font.weight: Font.Medium
                    font.features: ({ "tnum": 1 })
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
                            color: root.resolvedAccent

                            SequentialAnimation on height {
                                running: root.isActivelyPlayingAudio && root.visible && !root.isGrid
                                loops: Animation.Infinite
                                NumberAnimation { to: modelData.low; duration: modelData.dur; easing.type: Easing.InOutSine }
                                NumberAnimation { to: modelData.high; duration: modelData.dur; easing.type: Easing.InOutSine }
                            }
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 2
                    color: root.lightSurface ? "#2A2622" : "#08090C"
                    opacity: root.openProgress * (root.lightSurface ? 0.24 : 0.48)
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
                color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }

            SvgIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.isFavorite || root.isPhysicalCd
                name: root.isPhysicalCd ? "disc" : "star-filled"
                size: 10
                color: root.isPhysicalCd
                       ? (root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF")
                       : "#E5AE32"
            }
        }

        Text {
            width: parent.width
            text: root.year > 0 ? (root.artist + " · " + root.year) : root.artist
            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
            font.family: Theme.fontFamily
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }
}
