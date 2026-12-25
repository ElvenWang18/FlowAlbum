import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

// Zero-Jitter Listening Desk — Unified Album Detail View (Local Albums + Physical Audio CDs):
//  - 820±24px hysteresis + scale-based title transition (zero font.pixelSize reflow jitter!)
//  - Flat Hero Spatial Transition (zero jarring -12 deg center-axis twist)
//  - Subtle radial desk-lamp MultiEffect wash (<= 7% accent tint, zero hard edge)
//  - Fine 5% architectural concentric polar arc tick rail + flywheel-smooth wheel scrolling
//  - Local-album "编辑标签与封面" CreamButton emitting editLocalAlbumRequested()
//  - Full Dark & Light Gallery theme harmony
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

    signal backRequested()
    signal openBookletRequested()
    signal editLocalAlbumRequested()
    signal editCdMetadataRequested()
    signal chooseRipFolderRequested()

    property bool opened: false
    property color canvasColor: themeSpec ? themeSpec.bgCanvas : "#16171A"
    property real heroOriginX: 40
    property real heroOriginY: 96
    property real heroOriginSize: 184
    property bool hasHeroOrigin: false
    property bool openedFromShelf: false

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property color resolvedAccent: {
        if (lightSurface) {
            return themeSpec ? themeSpec.accent : "#2B5B84"
        }
        return appController.selectedAccentColor !== ""
               ? appController.selectedAccentColor
               : (themeSpec ? themeSpec.accentSoft : "#8CC4FF")
    }

    // True when the album currently shown in detail view IS the actively playing album
    readonly property bool isViewingPlayingAlbum: appController.hasActivePlayback && (
                                                      (root.isPhysicalCd && appController.isPlayingPhysicalCd) ||
                                                      (!root.isPhysicalCd && !appController.isPlayingPhysicalCd &&
                                                       appController.selectedAlbumId === appController.playingAlbumId)
                                                  )

    // Captures whether the disc should stay in the player deck as we close back to the shelf
    property bool closingWithDiscInPlayer: false

    // Unified 0..1 Hero Spatial Transition progress (0 = on shelf / dock, 1 = full detail stage)
    property real enterProgress: opened ? 1.0 : 0.0
    Behavior on enterProgress {
        NumberAnimation {
            duration: root.opened ? 460 : 340
            easing.type: root.opened ? Easing.OutQuint : Easing.InOutCubic
        }
    }

    visible: opened || enterProgress > 0.01
    enabled: opened
    clip: true

    readonly property bool isPhysicalCd: appController.isViewingPhysicalCd
    readonly property var activeTrackModel: isPhysicalCd ? cdController.trackModel : trackModel
    readonly property int activeTrackCount: activeTrackModel ? activeTrackModel.count : 0

    // Responsive layout breakpoint with 820±24px hysteresis (eliminates resize edge chatter!)
    property bool compactLayoutState: false
    function updateCompactBreakpoint() {
        if (width <= 0 || height <= 0) return
        if (compactLayoutState) {
            if (width > 844 && height > 482) {
                compactLayoutState = false
            }
        } else {
            if (width < 796 || height < 458) {
                compactLayoutState = true
            }
        }
    }
    onWidthChanged: updateCompactBreakpoint()
    onHeightChanged: updateCompactBreakpoint()
    Component.onCompleted: updateCompactBreakpoint()

    readonly property bool isCompactLayout: compactLayoutState
    readonly property bool canUseArcMode: !isCompactLayout
    readonly property bool useArcMode: canUseArcMode && (appController.detailTrackLayout !== "flat")
    readonly property bool isWideFlatLayout: canUseArcMode && (appController.detailTrackLayout === "flat")
    readonly property bool ultraNarrow: width < 480
    readonly property int padH: ultraNarrow ? 16 : (isCompactLayout ? 22 : 34)

    // Continuous 0..1 morph drivers for buttery horizontal resize & Arc <-> Flat transitions
    property real flatMorph: useArcMode ? 0.0 : 1.0
    Behavior on flatMorph {
        NumberAnimation { duration: 440; easing.type: Easing.InOutCubic }
    }

    property real compactMorph: isCompactLayout ? 1.0 : 0.0
    Behavior on compactMorph {
        NumberAnimation { duration: 480; easing.type: Easing.InOutQuint }
    }

    readonly property real discRetractFactor: Math.max(0.0, 1.0 - flatMorph * 2.15)
    readonly property real arcTracksFade: Math.max(0.0, 1.0 - flatMorph * 1.95)
    readonly property real flatListReveal: Math.max(0.0, Math.min(1.0, (flatMorph - 0.34) / 0.66))

    // Multi-disc filter for arc mode (0 = all discs, or specific discNumber)
    property int selectedDiscFilter: 0
    property var arcTrackEntries: []

    // Flywheel-smooth Arc wheel state
    property real targetScrollIndex: 0
    property real smoothScrollIndex: targetScrollIndex
    Behavior on smoothScrollIndex {
        NumberAnimation { duration: 320; easing.type: Easing.OutQuart }
    }

    // Disc draw progress (0 = tucked inside sleeve, 1 = 57% drawn out in listening stage)
    property real drawProgress: 0.0
    Behavior on drawProgress {
        NumberAnimation {
            duration: root.opened ? 500 : 260
            easing.type: root.opened ? Easing.OutCubic : Easing.InOutCubic
        }
    }

    Timer {
        id: discDrawDelay
        interval: 85
        repeat: false
        onTriggered: {
            if (root.opened && root.useArcMode) {
                root.drawProgress = 1.0
            }
        }
    }

    QtObject {
        id: detailCreamGroup
        property var meltedButton: null
    }

    function rebuildArcEntries() {
        var list = []
        var model = root.activeTrackModel
        if (!model) {
            arcTrackEntries = []
            return
        }
        var n = model.count
        for (var i = 0; i < n; ++i) {
            var item = model.get(i)
            if (root.selectedDiscFilter > 0 && item.discNumber !== root.selectedDiscFilter) {
                continue
            }
            item.sourceIndex = i
            list.push(item)
        }
        arcTrackEntries = list
        if (arcTrackEntries.length === 0) {
            targetScrollIndex = 0
        } else if (targetScrollIndex >= arcTrackEntries.length) {
            targetScrollIndex = arcTrackEntries.length - 1
        }
    }

    function focusPlayingTrackIfPresent() {
        for (var i = 0; i < arcTrackEntries.length; ++i) {
            if (arcTrackEntries[i].isPlayingTrack) {
                targetScrollIndex = i
                return
            }
        }
    }

    function triggerDiscDrawEntrance() {
        discDrawDelay.stop()
        if (root.opened && root.useArcMode) {
            drawProgress = root.openedFromShelf ? 0.34 : 0.0
            discDrawDelay.restart()
        } else {
            drawProgress = 0.0
        }
    }

    function playTrackBySourceIndex(srcIdx) {
        if (root.isPhysicalCd) {
            appController.playPhysicalCdAtTrack(srcIdx)
        } else {
            appController.playAlbumAtTrack(appController.selectedAlbumId, srcIdx)
        }
    }

    function playAlbumPrimary() {
        if (root.isPhysicalCd) {
            appController.playPhysicalCdFromStart()
        } else {
            appController.playAlbumFromStart(appController.selectedAlbumId)
        }
    }

    onOpenedChanged: {
        if (opened) {
            closingWithDiscInPlayer = false
            selectedDiscFilter = (appController.selectedAlbumHasMultipleDiscs && appController.selectedDiscNumbers.length > 0)
                                 ? appController.selectedDiscNumbers[0]
                                 : 0
            rebuildArcEntries()
            targetScrollIndex = 0
            focusPlayingTrackIfPresent()
            triggerDiscDrawEntrance()
        } else {
            discDrawDelay.stop()
            closingWithDiscInPlayer = root.isViewingPlayingAlbum
            if (!closingWithDiscInPlayer) {
                drawProgress = 0.0
            }
        }
    }

    onUseArcModeChanged: {
        if (opened && useArcMode) {
            rebuildArcEntries()
            drawProgress = 1.0
        }
    }

    onSelectedDiscFilterChanged: {
        rebuildArcEntries()
        targetScrollIndex = 0
    }

    Connections {
        target: appController
        function onSelectedAlbumChanged() {
            if (!root.visible) return
            root.selectedDiscFilter = (appController.selectedAlbumHasMultipleDiscs && appController.selectedDiscNumbers.length > 0)
                                      ? appController.selectedDiscNumbers[0]
                                      : 0
            root.rebuildArcEntries()
            root.targetScrollIndex = 0
            root.focusPlayingTrackIfPresent()
            if (root.opened) {
                root.triggerDiscDrawEntrance()
            }
        }
        function onPlaybackInfoChanged() {
            if (!root.visible) return
            root.rebuildArcEntries()
            if (!snapTimer.running) {
                root.focusPlayingTrackIfPresent()
            }
        }
    }

    Connections {
        target: trackModel
        function onCountChanged() { if (root.visible && !root.isPhysicalCd) root.rebuildArcEntries() }
        function onDataChanged() { if (root.visible && !root.isPhysicalCd) root.rebuildArcEntries() }
        function onModelReset() { if (root.visible && !root.isPhysicalCd) root.rebuildArcEntries() }
    }

    Connections {
        target: cdController.trackModel
        function onCountChanged() { if (root.visible && root.isPhysicalCd) root.rebuildArcEntries() }
        function onDataChanged() { if (root.visible && root.isPhysicalCd) root.rebuildArcEntries() }
        function onModelReset() { if (root.visible && root.isPhysicalCd) root.rebuildArcEntries() }
    }

    Timer {
        id: snapTimer
        interval: 190
        repeat: false
        onTriggered: {
            if (root.arcTrackEntries.length > 0) {
                var maxIdx = root.arcTrackEntries.length - 1
                root.targetScrollIndex = Math.max(0, Math.min(maxIdx, Math.round(root.targetScrollIndex)))
            }
        }
    }

    // Theme-matched solid backdrop smoothly fading in as the cabinet recedes into depth
    Rectangle {
        anchors.fill: parent
        color: root.canvasColor
        opacity: Math.min(1.0, root.enterProgress * 1.32)
        Behavior on color { ColorAnimation { duration: 420 } }
    }

    // Subtle radial desk-lamp wash (<= 7% accent tint via smooth MultiEffect blur — ZERO hard circle edge!)
    Item {
        id: deskLampWash
        x: Math.round(unifiedStage.coverX - 180)
        y: Math.round(unifiedStage.coverY - 160)
        width: Math.round(unifiedStage.coverSize + 440)
        height: Math.round(unifiedStage.coverSize + 360)
        opacity: (root.lightSurface ? 0.045 : 0.065) * root.enterProgress
        visible: opacity > 0.002

        Item {
            id: lampStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                anchors.centerIn: parent
                width: Math.max(120, parent.width * 0.42)
                height: Math.max(120, parent.height * 0.42)
                radius: Math.min(width, height) * 0.5
                color: appController.selectedAccentColor !== "" ? appController.selectedAccentColor : root.resolvedAccent
                Behavior on color { ColorAnimation { duration: 520 } }
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: lampStage
            blurEnabled: true
            blurMax: 64
            blur: 1.0
        }
    }

    // =========================================================================
    // TOP UTILITY BAR (Physical CD badge, Multi-disc selector, Arc <-> Flat switch)
    // =========================================================================
    RowLayout {
        id: topUtilityRow
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: 12
        anchors.leftMargin: root.padH
        anchors.rightMargin: root.padH
        height: 36
        z: 40
        spacing: 10
        opacity: Math.max(0.0, (root.enterProgress - 0.22) / 0.78)

        // Physical CD drive badge
        Rectangle {
            visible: root.isPhysicalCd
            height: 24
            radius: 12
            implicitWidth: cdTopTagRow.implicitWidth + 18
            color: Theme.withAlpha(root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF",
                                   root.lightSurface ? 0.14 : 0.12)
            border.width: 1
            border.color: Theme.withAlpha(root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF",
                                          root.lightSurface ? 0.34 : 0.28)

            Row {
                id: cdTopTagRow
                anchors.centerIn: parent
                spacing: 6
                SvgIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "disc"
                    size: 12
                    color: root.lightSurface ? root.themeSpec.accent : "#8CC4FF"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: cdController.driveLetter + (cdController.driveModel !== "" ? (" · " + cdController.driveModel) : "")
                    color: root.lightSurface ? root.themeSpec.accent : "#B6D8FF"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }
        }

        // Multi-disc switcher pills (for multi-disc albums in Arc mode)
        Row {
            visible: root.arcTracksFade > 0.05 && appController.selectedAlbumHasMultipleDiscs && appController.selectedDiscNumbers.length > 1
            opacity: root.arcTracksFade
            spacing: 6

            Repeater {
                model: appController.selectedDiscNumbers
                Rectangle {
                    required property var modelData
                    readonly property bool isSelected: root.selectedDiscFilter === modelData
                    height: 24
                    radius: 12
                    width: discPillTxt.implicitWidth + 18
                    color: isSelected
                           ? (root.lightSurface ? "#1C191A1E" : "#26FFFFFF")
                           : (discPillM.containsMouse ? (root.themeSpec ? root.themeSpec.surfaceHover : "#14FFFFFF") : "transparent")
                    border.width: 1
                    border.color: isSelected
                                  ? (root.themeSpec ? root.themeSpec.borderHighlight : "#38FFFFFF")
                                  : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")

                    Text {
                        id: discPillTxt
                        anchors.centerIn: parent
                        text: "DISC " + modelData
                        color: isSelected
                               ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                               : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E96")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.weight: isSelected ? Font.DemiBold : Font.Normal
                        font.letterSpacing: 0.8
                    }

                    MouseArea {
                        id: discPillM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedDiscFilter = modelData
                    }
                }
            }
        }

        Item { Layout.fillWidth: true }

        // Minimalist CreamButton switching Arc Disc-Draw <-> Traditional Flat List
        CreamButton {
            visible: root.canUseArcMode
            themeSpec: root.themeSpec
            Layout.alignment: Qt.AlignTop
            baseWidth: 32
            baseHeight: 32
            meltedHeight: 56
            iconName: root.useArcMode ? "flat-list" : "arc-list"
            label: root.useArcMode ? "传统直列" : "抽碟弧形"
            iconSize: 15
            groupState: detailCreamGroup
            onClicked: {
                appController.detailTrackLayout = root.useArcMode ? "flat" : "arc"
            }
        }
    }

    // =========================================================================
    // UNIFIED SINGLE-STAGE MORPHING WORKSPACE (strictly clear above bottom PlayerBar)
    // =========================================================================
    Item {
        id: unifiedStage
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 86
        clip: false

        // --- 1. Target Geometry for Wide Mode (Arc & Wide-Flat) ---
        readonly property real wideCoverSize: Math.max(210, Math.min(268, Math.min(width * 0.235, height * 0.43)))
        readonly property real wideCoverLeft: Math.max(28, Math.min(50, width * 0.04))
        readonly property real wideCoverTop: root.isWideFlatLayout
                                             ? 56
                                             : Math.max(54, Math.min(112, (height - wideCoverSize - 178) * 0.44))

        // --- 2. Target Geometry for Compact Mode (Horizontal Narrow) ---
        readonly property real compactCoverSize: Math.max(94, Math.min(128, Math.round(width * 0.23)))
        readonly property real compactCoverLeft: root.padH
        readonly property real compactCoverTop: root.isPhysicalCd ? 50 : 18

        // --- 3. Smoothly Morphed Cover Target (Wide <-> Compact) ---
        readonly property real targetCoverX: wideCoverLeft + (compactCoverLeft - wideCoverLeft) * root.compactMorph
        readonly property real targetCoverY: wideCoverTop + (compactCoverTop - wideCoverTop) * root.compactMorph
        readonly property real targetCoverSize: wideCoverSize + (compactCoverSize - wideCoverSize) * root.compactMorph

        // --- 4. Hero Spatial Flight Interpolation (Shelf/Dock origin <-> Stage Target) ---
        readonly property real heroStartX: root.hasHeroOrigin ? root.heroOriginX : (targetCoverX - 18)
        readonly property real heroStartY: root.hasHeroOrigin ? root.heroOriginY : (targetCoverY + 24)
        readonly property real heroStartSize: root.hasHeroOrigin ? root.heroOriginSize : (targetCoverSize * 0.86)
        readonly property real liftArc: Math.sin(root.enterProgress * Math.PI)

        readonly property real coverX: heroStartX + (targetCoverX - heroStartX) * root.enterProgress
        readonly property real coverY: heroStartY + (targetCoverY - heroStartY) * root.enterProgress
        readonly property real coverSize: heroStartSize + (targetCoverSize - heroStartSize) * root.enterProgress

        // --- 5. Optical Disc Geometry ---
        readonly property real effectiveDiscDraw: root.drawProgress * root.discRetractFactor
        readonly property real discRadius: coverSize * 0.485
        readonly property real discDiameter: discRadius * 2.0
        readonly property real discClosedCenterX: coverX + coverSize * 0.5
        readonly property real discOpenCenterX: coverX + coverSize + discRadius * 0.14
        readonly property real deckReturnDriftY: root.closingWithDiscInPlayer ? (1.0 - root.enterProgress) * 92.0 : 0.0
        readonly property real deckReturnScale: root.closingWithDiscInPlayer ? (1.0 - (1.0 - root.enterProgress) * 0.26) : 1.0
        readonly property real discCenterX: discClosedCenterX + (discOpenCenterX - discClosedCenterX) * effectiveDiscDraw
        readonly property real discCenterY: coverY + coverSize * 0.5 + deckReturnDriftY

        // Polar arc geometry
        readonly property real arcRadius: discRadius + Math.max(22, coverSize * 0.10)
        readonly property real angleStepDeg: 14.2

        // --- 6. Collision-Free Curved Trajectory for Album Metadata + Control Buttons ---
        readonly property real wideMetaX: wideCoverLeft
        readonly property real wideMetaY: wideCoverTop + wideCoverSize + 18
        readonly property real wideMetaW: Math.max(wideCoverSize + 44, 276)

        readonly property real compactMetaX: compactCoverLeft + compactCoverSize + (root.ultraNarrow ? 14 : 18)
        readonly property real compactMetaY: compactCoverTop + 2
        readonly property real compactMetaW: Math.max(160, width - compactMetaX - root.padH)

        readonly property real metaEaseX: 1.0 - Math.pow(1.0 - root.compactMorph, 2.2)
        readonly property real metaEaseY: Math.pow(root.compactMorph, 1.75)
        readonly property real metaBowX: 4.0 * root.compactMorph * (1.0 - root.compactMorph) * 62.0

        readonly property real metaX: wideMetaX + (compactMetaX - wideMetaX) * metaEaseX + metaBowX
        readonly property real metaY: wideMetaY + (compactMetaY - wideMetaY) * metaEaseY + (1.0 - root.enterProgress) * 18
        readonly property real metaW: wideMetaW + (compactMetaW - wideMetaW) * root.compactMorph

        // --- 7. Vertical Flat TrackList Container Geometry ---
        readonly property real compactHeaderBottom: Math.max(compactCoverTop + compactCoverSize,
                                                             compactMetaY + unifiedMetaBlock.implicitHeight)
        readonly property real wideListX: wideCoverLeft + wideCoverSize + 44
        readonly property real wideListY: 56
        readonly property real wideListW: Math.max(240, width - wideListX - root.padH)
        readonly property real wideListH: Math.max(120, height - wideListY - 8)

        readonly property real compactListX: root.padH
        readonly property real compactListY: compactHeaderBottom + 16
        readonly property real compactListW: Math.max(200, width - root.padH * 2)
        readonly property real compactListH: Math.max(120, height - compactListY - 6)

        readonly property real flatListX: wideListX + (compactListX - wideListX) * root.compactMorph
        readonly property real flatListY: wideListY + (compactListY - wideListY) * root.compactMorph
        readonly property real flatListW: wideListW + (compactListW - wideListW) * root.compactMorph
        readonly property real flatListH: wideListH + (compactListH - wideListH) * root.compactMorph

        // Flywheel-like wheel interaction for Polar Arc mode
        WheelHandler {
            id: arcWheelHandler
            enabled: root.useArcMode && root.flatMorph < 0.25
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                if (root.arcTrackEntries.length <= 1) return
                var maxIdx = root.arcTrackEntries.length - 1
                if (event.pixelDelta && Math.abs(event.pixelDelta.y) > 0) {
                    var stepFrac = -event.pixelDelta.y / 58.0
                    root.targetScrollIndex = Math.max(0, Math.min(maxIdx, root.targetScrollIndex + stepFrac))
                    snapTimer.restart()
                } else {
                    var deltaY = event.angleDelta.y
                    if (Math.abs(deltaY) >= 100) {
                        var steps = deltaY > 0 ? -1 : 1
                        root.targetScrollIndex = Math.max(0, Math.min(maxIdx, Math.round(root.targetScrollIndex) + steps))
                        snapTimer.stop()
                    } else {
                        root.targetScrollIndex = Math.max(0, Math.min(maxIdx, root.targetScrollIndex - deltaY / 88.0))
                        snapTimer.restart()
                    }
                }
            }
        }

        // Fine 5% architectural concentric polar arc tick rail + 3-o'clock focus notch
        Canvas {
            id: polarTickRail
            z: 1
            readonly property real railRadius: unifiedStage.arcRadius - 8
            x: Math.round(unifiedStage.discCenterX - railRadius - 14)
            y: Math.round(unifiedStage.discCenterY - railRadius - 14)
            width: Math.round((railRadius + 14) * 2)
            height: Math.round((railRadius + 14) * 2)
            opacity: unifiedStage.effectiveDiscDraw * root.arcTracksFade * root.enterProgress
            visible: opacity > 0.01

            property color railInk: root.lightSurface ? "#191A1E" : "#FFFFFF"
            property color focusAccent: root.resolvedAccent
            onRailRadiusChanged: requestPaint()
            onRailInkChanged: requestPaint()
            onFocusAccentChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()

            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var cx = width * 0.5
                var cy = height * 0.5
                var r = railRadius
                if (r < 40) return

                var ink = railInk
                var startRad = -64.0 * Math.PI / 180.0
                var endRad = 64.0 * Math.PI / 180.0

                // Fine 5% concentric architectural arc hairline
                ctx.beginPath()
                ctx.arc(cx, cy, r, startRad, endRad, false)
                ctx.strokeStyle = "rgba(" + Math.round(ink.r * 255) + "," + Math.round(ink.g * 255) + "," + Math.round(ink.b * 255) + ", 0.055)"
                ctx.lineWidth = 1
                ctx.stroke()

                // Secondary inner faint concentric reference arc
                ctx.beginPath()
                ctx.arc(cx, cy, r - 6, startRad * 0.85, endRad * 0.85, false)
                ctx.strokeStyle = "rgba(" + Math.round(ink.r * 255) + "," + Math.round(ink.g * 255) + "," + Math.round(ink.b * 255) + ", 0.03)"
                ctx.lineWidth = 1
                ctx.stroke()

                // Architectural radial degree ticks at every angleStepDeg
                var step = unifiedStage.angleStepDeg
                for (var deg = -56.8; deg <= 57.0; deg += step) {
                    var rad = deg * Math.PI / 180.0
                    var isCenter = Math.abs(deg) < 1.0
                    var innerR = isCenter ? (r - 6) : (r - 3)
                    var outerR = isCenter ? (r + 5) : (r + 2)
                    ctx.beginPath()
                    ctx.moveTo(cx + innerR * Math.cos(rad), cy + innerR * Math.sin(rad))
                    ctx.lineTo(cx + outerR * Math.cos(rad), cy + outerR * Math.sin(rad))
                    if (isCenter) {
                        var ac = focusAccent
                        ctx.strokeStyle = "rgba(" + Math.round(ac.r * 255) + "," + Math.round(ac.g * 255) + "," + Math.round(ac.b * 255) + ", 0.72)"
                        ctx.lineWidth = 1.8
                    } else {
                        ctx.strokeStyle = "rgba(" + Math.round(ink.r * 255) + "," + Math.round(ink.g * 255) + "," + Math.round(ink.b * 255) + ", 0.08)"
                        ctx.lineWidth = 1
                    }
                    ctx.stroke()
                }
            }
        }

        // =====================================================================
        // LAYER 1: METALLIC OPTICAL DISC (Behind Cover; retracts inside sleeve on resize/flat)
        // =====================================================================
        OpticalDiscArt {
            id: detailOpticalDisc
            z: 2
            discSize: unifiedStage.discDiameter
            x: unifiedStage.discCenterX - unifiedStage.discRadius
            y: unifiedStage.discCenterY - unifiedStage.discRadius
            scale: unifiedStage.deckReturnScale
            // Tactile -7 deg/track wheel follow ONLY — NEVER spins during playback
            discRotation: -root.smoothScrollIndex * 7.0 * unifiedStage.effectiveDiscDraw
            sheenOpacity: 0.25
            showShadow: unifiedStage.effectiveDiscDraw > 0.08
            shadowOffsetX: 4
            shadowOffsetY: 10
            opacity: root.closingWithDiscInPlayer
                     ? Math.max(0.0, root.enterProgress * 1.15) * root.discRetractFactor
                     : Math.min(1.0, unifiedStage.effectiveDiscDraw * 1.45) * Math.min(1.0, root.enterProgress * 1.8)
            visible: opacity > 0.01
        }

        // =====================================================================
        // LAYER 2: SINGLE PERSISTENT ALBUM COVER (Smooth Flat Hero Lift — zero -12 deg twist!)
        // =====================================================================
        Item {
            id: unifiedCoverBox
            z: 6
            x: unifiedStage.coverX
            y: unifiedStage.coverY
            width: unifiedStage.coverSize
            height: unifiedStage.coverSize
            scale: 1.0 + (root.hasHeroOrigin ? (0.042 * unifiedStage.liftArc) : 0.0)
            opacity: root.hasHeroOrigin ? Math.min(1.0, root.enterProgress * 4.5) : root.enterProgress

            RoundedCoverArt {
                anchors.fill: parent
                themeSpec: root.themeSpec
                sourceUrl: appController.selectedAlbumCoverUrl
                radius: 8 - 2 * root.compactMorph
                fallbackColor: root.isPhysicalCd
                               ? (root.lightSurface ? "#DCE2EC" : "#242731")
                               : (root.lightSurface ? "#E4DFD6" : "#2C2C2E")
                fallbackIcon: root.isPhysicalCd ? "disc" : "music-note"
                fallbackIconSize: Math.round(56 - 22 * root.compactMorph)
                fallbackIconColor: root.isPhysicalCd
                                   ? (root.lightSurface ? "#78326090" : "#76C8E2FF")
                                   : (root.lightSurface ? "#5A191A1E" : "#58FFFFFF")
                decodeSize: 640
                shadowEnabled: true
                shadowBlur: 0.62 + 0.20 * unifiedStage.liftArc
                shadowVerticalOffset: 10 + 8 * unifiedStage.liftArc
            }

            Rectangle {
                anchors.fill: parent
                radius: 8 - 2 * root.compactMorph
                color: "transparent"
                border.width: 1
                border.color: root.isViewingPlayingAlbum
                              ? Theme.withAlpha(root.resolvedAccent, 0.40)
                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF")
            }
        }

        // =====================================================================
        // LAYER 3: SINGLE PERSISTENT METADATA & ACTION CONSOLE
        //          Zero-jitter elevated 25px typography via crisp scale transform!
        // =====================================================================
        ColumnLayout {
            id: unifiedMetaBlock
            z: 10
            x: unifiedStage.metaX
            y: unifiedStage.metaY
            width: unifiedStage.metaW
            spacing: root.compactMorph > 0.5 ? 9 : 13
            opacity: Math.max(0.0, (root.enterProgress - 0.22) / 0.78)

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                // Elevated 25px title using crisp scale transform (ZERO font.pixelSize reflow jitter!)
                Item {
                    id: titleScaleSlot
                    Layout.fillWidth: true
                    readonly property real titleScale: 1.0 - 0.24 * root.compactMorph
                    Layout.preferredHeight: Math.ceil(albumTitleText.implicitHeight * titleScale)

                    Text {
                        id: albumTitleText
                        width: titleScaleSlot.width
                        text: appController.selectedAlbumTitle
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                        font.family: Theme.fontFamily
                        font.pixelSize: 25
                        font.weight: Font.Bold
                        font.letterSpacing: -0.2
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        scale: titleScaleSlot.titleScale
                        transformOrigin: Item.TopLeft
                    }
                }

                Item {
                    id: artistScaleSlot
                    Layout.fillWidth: true
                    readonly property real artistScale: 1.0 - 0.10 * root.compactMorph
                    Layout.preferredHeight: Math.ceil(albumArtistText.implicitHeight * artistScale)

                    Text {
                        id: albumArtistText
                        width: artistScaleSlot.width
                        text: appController.selectedAlbumArtist
                        color: root.resolvedAccent
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        scale: artistScaleSlot.artistScale
                        transformOrigin: Item.TopLeft
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: appController.selectedAlbumMetaText
                    color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                    elide: Text.ElideRight
                }
            }

            // Primary Action Row (Local vs Physical CD)
            Flow {
                Layout.fillWidth: true
                spacing: root.ultraNarrow ? 6 : 8
                z: 20

                // Primary Play Button (high-contrast inverted pill for both Dark and Light Gallery!)
                Rectangle {
                    width: root.ultraNarrow ? 88 : 104
                    height: root.compactMorph > 0.5 ? 32 : 35
                    radius: 8
                    color: root.lightSurface
                           ? (primaryPlayMouse.containsMouse ? "#2B2D35" : "#191A1E")
                           : (primaryPlayMouse.containsMouse ? "#FFFFFF" : "#EBEBF0")
                    scale: primaryPlayMouse.pressed ? 0.96 : 1.0
                    Behavior on scale { NumberAnimation { duration: 100 } }
                    Behavior on color { ColorAnimation { duration: 140 } }

                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        SvgIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "play"
                            size: 13
                            color: root.lightSurface ? "#FFFFFF" : "#141416"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "播放"
                            color: root.lightSurface ? "#FFFFFF" : "#141416"
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        id: primaryPlayMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.playAlbumPrimary()
                    }
                }

                // Local album: Favorite
                CreamButton {
                    visible: !root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                    label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                    iconSize: 16
                    iconColor: appController.selectedAlbumFavorite
                               ? "#E5AE32"
                               : (root.themeSpec ? root.themeSpec.iconDefault : "#D6D6DC")
                    activeIconColor: appController.selectedAlbumFavorite
                                     ? "#E5AE32"
                                     : (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                    active: appController.selectedAlbumFavorite
                    groupState: detailCreamGroup
                    onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                }

                // Local album: Digital Booklet
                CreamButton {
                    visible: !root.isPhysicalCd && appController.selectedBookletCount > 0
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: "booklet"
                    label: "内页 · " + appController.selectedBookletCount + " 页"
                    iconSize: 15
                    groupState: detailCreamGroup
                    onClicked: root.openBookletRequested()
                }

                // Local album: Edit Tags & HD Cover (NEW V1.0)
                CreamButton {
                    visible: !root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 58
                    iconName: "edit-tag"
                    label: "编辑标签与封面"
                    iconSize: 15
                    groupState: detailCreamGroup
                    onClicked: root.editLocalAlbumRequested()
                }

                // Physical CD compact action buttons
                CreamButton {
                    visible: root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: "rip"
                    label: cdController.isRipping ? "取消抓轨" : "无损抓轨"
                    iconSize: 15
                    active: cdController.isRipping
                    hasBadgeDot: cdController.isRipping
                    badgeColor: root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF"
                    groupState: detailCreamGroup
                    onClicked: {
                        if (cdController.isRipping) cdController.cancelRip()
                        else cdController.startRip()
                    }
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: "disc"
                    label: cdController.listenAndRipEnabled ? "边听边抓：开" : "边听边抓"
                    iconSize: 15
                    active: cdController.listenAndRipEnabled
                    hasBadgeDot: cdController.listenAndRipEnabled
                    badgeColor: "#44C98C"
                    groupState: detailCreamGroup
                    onClicked: cdController.listenAndRipEnabled = !cdController.listenAndRipEnabled
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: "edit-tag"
                    label: "版本与标签"
                    iconSize: 15
                    groupState: detailCreamGroup
                    onClicked: root.editCdMetadataRequested()
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    themeSpec: root.themeSpec
                    baseWidth: root.compactMorph > 0.5 ? 32 : 35
                    baseHeight: root.compactMorph > 0.5 ? 32 : 35
                    meltedHeight: 56
                    iconName: "eject"
                    label: "弹出光盘"
                    iconSize: 15
                    enabledBtn: !cdController.isEjecting
                    groupState: detailCreamGroup
                    onClicked: cdController.ejectDisc()
                }
            }

            // Physical CD secondary micro-bar: FLAC | ALAC | WAV micro-capsule <-> 3px rip progress bar
            Item {
                visible: root.isPhysicalCd
                Layout.fillWidth: true
                Layout.preferredHeight: 28

                RowLayout {
                    anchors.fill: parent
                    visible: !cdController.isRipping
                    spacing: 8

                    Rectangle {
                        height: 22
                        radius: 11
                        implicitWidth: fmtRow.implicitWidth + 6
                        color: root.lightSurface ? "#0C191A1E" : "#12FFFFFF"
                        border.width: 1
                        border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF"

                        Row {
                            id: fmtRow
                            anchors.centerIn: parent
                            spacing: 2

                            Repeater {
                                model: [
                                    { id: "flac", label: "FLAC" },
                                    { id: "alac", label: "ALAC" },
                                    { id: "wav",  label: "WAV"  }
                                ]
                                Rectangle {
                                    required property var modelData
                                    readonly property bool sel: cdController.ripFormat === modelData.id
                                    readonly property bool avail: modelData.id === "wav" || cdController.ffmpegAvailable
                                    width: 42
                                    height: 16
                                    radius: 8
                                    color: sel
                                           ? (root.lightSurface ? "#22191A1E" : "#2EFFFFFF")
                                           : (fmtM.containsMouse && avail ? (root.themeSpec ? root.themeSpec.surfaceHover : "#16FFFFFF") : "transparent")
                                    opacity: avail ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: sel
                                               ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                               : (root.themeSpec ? root.themeSpec.textSecondary : "#A0A0AA")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 10
                                        font.weight: sel ? Font.DemiBold : Font.Medium
                                    }

                                    MouseArea {
                                        id: fmtM
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: avail
                                        cursorShape: avail ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: cdController.ripFormat = modelData.id
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        visible: !root.ultraNarrow
                        Layout.fillWidth: true
                        text: cdController.ripStatusText !== ""
                              ? cdController.ripStatusText
                              : (cdController.ripOutputRoot !== "" ? "归档目录已就绪" : "首次抓轨选择目录")
                        color: dirM.containsMouse
                               ? (root.themeSpec ? root.themeSpec.textPrimary : "#C8C8D2")
                               : (root.themeSpec ? root.themeSpec.textMuted : "#787882")
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        elide: Text.ElideRight

                        MouseArea {
                            id: dirM
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.chooseRipFolderRequested()
                        }
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    spacing: 5
                    visible: cdController.isRipping

                    Rectangle {
                        width: parent.width
                        height: 3
                        radius: 1.5
                        color: root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF"

                        Rectangle {
                            width: parent.width * cdController.ripProgress
                            height: parent.height
                            radius: 1.5
                            color: root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF"
                            Behavior on width { NumberAnimation { duration: 160 } }
                        }
                    }

                    Text {
                        width: parent.width
                        text: cdController.ripStatusText
                        color: root.lightSurface ? root.themeSpec.accent : "#A8D0FF"
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.features: ({ "tnum": 1 })
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // =====================================================================
        // LAYER 4A: POLAR ARC TRACKLIST
        // =====================================================================
        Item {
            id: polarTrackLayer
            anchors.fill: parent
            z: 8
            visible: root.arcTracksFade > 0.01 && root.drawProgress > 0.02
            enabled: root.useArcMode && root.flatMorph < 0.25

            Repeater {
                model: root.arcTrackEntries

                Item {
                    id: arcTrackDelegate
                    required property int index
                    required property var modelData

                    readonly property real delta: index - root.smoothScrollIndex
                    readonly property real thetaDeg: delta * unifiedStage.angleStepDeg
                    readonly property bool withinWindow: Math.abs(thetaDeg) <= 64.0
                    readonly property real clampedDeg: Math.max(-64.0, Math.min(64.0, thetaDeg))
                    readonly property real morphSweepDeg: root.compactMorph * 26.0
                    readonly property real thetaRad: (clampedDeg + morphSweepDeg) * Math.PI / 180.0

                    readonly property real focusFactor: Math.max(0.0, 1.0 - Math.abs(delta))
                    readonly property real focusPopX: focusFactor * 16.0 * (1.0 - root.flatMorph)
                    readonly property bool isPlayingItem: Boolean(modelData.isPlayingTrack)

                    readonly property real arcBaseX: Math.round(unifiedStage.discCenterX + unifiedStage.arcRadius * Math.cos(thetaRad) + focusPopX)
                    readonly property real arcBaseY: Math.round(unifiedStage.discCenterY + unifiedStage.arcRadius * Math.sin(thetaRad) - height * 0.5)

                    visible: withinWindow
                    x: Math.round(arcBaseX + (unifiedStage.compactListX + 12 - arcBaseX) * root.compactMorph * 0.42)
                    y: Math.round(arcBaseY + root.compactMorph * 64.0)
                    width: Math.max(150, Math.min(460, unifiedStage.width - x - root.padH))
                    height: 44
                    z: Math.round(focusFactor * 50)
                    transformOrigin: Item.Left
                    scale: (0.96 + focusFactor * 0.055) * (1.0 - root.flatMorph * 0.04)
                    opacity: Math.max(0.16, 1.0 - Math.abs(delta) * 0.19) *
                             unifiedStage.effectiveDiscDraw *
                             root.arcTracksFade *
                             Math.max(0.0, (root.enterProgress - 0.15) / 0.85)

                    Rectangle {
                        anchors.fill: parent
                        radius: 10
                        color: arcTrackDelegate.isPlayingItem
                               ? (root.lightSurface ? "#14191A1E" : "#1FFFFFFF")
                               : (arcItemMouse.containsMouse
                                  ? (root.themeSpec ? root.themeSpec.surfaceHover : "#16FFFFFF")
                                  : (arcTrackDelegate.focusFactor > 0.55
                                     ? (root.lightSurface ? "#0B191A1E" : "#11FFFFFF")
                                     : "transparent"))
                        border.width: (arcTrackDelegate.focusFactor > 0.65 || arcTrackDelegate.isPlayingItem) ? 1 : 0
                        border.color: arcTrackDelegate.isPlayingItem
                                      ? Theme.withAlpha(root.resolvedAccent, 0.45)
                                      : (root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF")
                        Behavior on color { ColorAnimation { duration: 130 } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            Item {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22

                                SvgIcon {
                                    anchors.centerIn: parent
                                    visible: arcTrackDelegate.isPlayingItem
                                    name: appController.isPlaying ? "pause" : "play"
                                    size: 13
                                    color: root.resolvedAccent
                                }

                                Text {
                                    anchors.centerIn: parent
                                    visible: !arcTrackDelegate.isPlayingItem
                                    text: (arcTrackDelegate.modelData.trackNumber > 0
                                           ? arcTrackDelegate.modelData.trackNumber
                                           : (arcTrackDelegate.modelData.sourceIndex + 1))
                                          .toString().padStart(2, "0")
                                    color: arcTrackDelegate.focusFactor > 0.55
                                           ? (root.themeSpec ? root.themeSpec.textSecondary : "#C4C6D0")
                                           : (root.themeSpec ? root.themeSpec.textMuted : "#6E707A")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    font.features: ({ "tnum": 1 })
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    Layout.fillWidth: true
                                    text: arcTrackDelegate.modelData.title
                                    color: (arcTrackDelegate.isPlayingItem || arcTrackDelegate.focusFactor > 0.55)
                                           ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                           : (root.lightSurface ? "#3E4048" : "#D4D4DC")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    font.weight: (arcTrackDelegate.isPlayingItem || arcTrackDelegate.focusFactor > 0.55)
                                                 ? Font.DemiBold
                                                 : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: arcTrackDelegate.modelData.artist
                                    color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E96"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    visible: arcTrackDelegate.modelData.artist !== "" &&
                                             arcTrackDelegate.modelData.artist !== appController.selectedAlbumArtist
                                }
                            }

                            Item {
                                visible: !root.isPhysicalCd
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24

                                SvgIcon {
                                    anchors.centerIn: parent
                                    name: arcTrackDelegate.modelData.isLoved ? "heart-filled" : "heart-outline"
                                    size: 13
                                    color: arcTrackDelegate.modelData.isLoved
                                           ? "#FA4B66"
                                           : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                                    opacity: (arcTrackDelegate.modelData.isLoved || arcItemMouse.containsMouse) ? 1.0 : 0.0
                                    Behavior on opacity { NumberAnimation { duration: 130 } }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        mouse.accepted = true
                                        appController.toggleTrackLoved(arcTrackDelegate.modelData.trackId)
                                    }
                                }
                            }

                            Text {
                                Layout.preferredWidth: 40
                                horizontalAlignment: Text.AlignRight
                                text: arcTrackDelegate.modelData.durationText
                                color: arcTrackDelegate.focusFactor > 0.55
                                       ? (root.themeSpec ? root.themeSpec.textSecondary : "#B4B6C0")
                                       : (root.themeSpec ? root.themeSpec.textMuted : "#767882")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.features: ({ "tnum": 1 })
                            }
                        }

                        MouseArea {
                            id: arcItemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            z: -1
                            onClicked: {
                                root.targetScrollIndex = arcTrackDelegate.index
                                if (arcTrackDelegate.isPlayingItem) {
                                    appController.togglePlayPause()
                                } else {
                                    root.playTrackBySourceIndex(arcTrackDelegate.modelData.sourceIndex)
                                }
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // LAYER 4B: FLAT SCROLLABLE TRACKLIST
        // =====================================================================
        Item {
            id: flatTrackContainer
            z: 9
            x: unifiedStage.flatListX
            y: unifiedStage.flatListY + (1.0 - root.flatListReveal) * 26.0 + (1.0 - root.enterProgress) * 20.0
            width: unifiedStage.flatListW
            height: unifiedStage.flatListH
            opacity: root.flatListReveal * Math.max(0.0, (root.enterProgress - 0.18) / 0.82)
            visible: opacity > 0.01
            enabled: !root.useArcMode && root.flatListReveal > 0.45

            Rectangle {
                visible: root.compactMorph > 0.45
                opacity: Math.max(0.0, (root.compactMorph - 0.45) / 0.55)
                anchors.top: parent.top
                anchors.topMargin: -8
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: root.themeSpec ? root.themeSpec.borderSubtle : "#12FFFFFF"
            }

            ListView {
                id: trackListView
                anchors.fill: parent
                clip: true
                model: root.activeTrackModel
                spacing: 2
                bottomMargin: 16
                boundsBehavior: Flickable.StopAtBounds

                section.property: appController.selectedAlbumHasMultipleDiscs ? "discNumber" : ""
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: trackListView.width - 4
                    height: 30

                    RowLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 4
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        Text {
                            text: "DISC " + section
                            color: root.themeSpec ? root.themeSpec.textMuted : "#76767E"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.5
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: root.themeSpec ? root.themeSpec.borderSubtle : "#12FFFFFF"
                        }
                    }
                }

                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }

                delegate: Rectangle {
                    id: trackRow
                    required property int index
                    required property var trackId
                    required property int discNumber
                    required property int trackNumber
                    required property string title
                    required property string artist
                    required property string durationText
                    required property string qualityBadge
                    required property bool isLoved
                    required property bool isPlayingTrack

                    width: trackListView.width - 4
                    height: 46
                    radius: 8
                    color: isPlayingTrack
                           ? (root.lightSurface ? "#14191A1E" : "#18FFFFFF")
                           : (rowMouse.containsMouse
                              ? (root.themeSpec ? root.themeSpec.surfaceHover : "#0EFFFFFF")
                              : "transparent")
                    Behavior on color { ColorAnimation { duration: 120 } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        Item {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24

                            SvgIcon {
                                anchors.centerIn: parent
                                visible: trackRow.isPlayingTrack
                                name: appController.isPlaying ? "pause" : "play"
                                size: 13
                                color: root.resolvedAccent
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: !trackRow.isPlayingTrack
                                text: (trackRow.trackNumber > 0 ? trackRow.trackNumber : (trackRow.index + 1))
                                      .toString().padStart(2, "0")
                                color: root.themeSpec ? root.themeSpec.textMuted : "#76767E"
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                font.features: ({ "tnum": 1 })
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: trackRow.title
                                color: trackRow.isPlayingTrack
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.lightSurface ? "#282A30" : "#ECECF0")
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: trackRow.isPlayingTrack ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: trackRow.artist
                                color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                visible: trackRow.artist !== "" && trackRow.artist !== appController.selectedAlbumArtist
                            }
                        }

                        Text {
                            visible: !root.isCompactLayout && trackRow.qualityBadge !== ""
                            text: trackRow.qualityBadge
                            color: root.themeSpec ? root.themeSpec.textMuted : "#6C6C72"
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }

                        Item {
                            visible: !root.isPhysicalCd
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26

                            SvgIcon {
                                anchors.centerIn: parent
                                name: trackRow.isLoved ? "heart-filled" : "heart-outline"
                                size: 14
                                color: trackRow.isLoved
                                       ? "#FA4B66"
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                                opacity: (trackRow.isLoved || rowMouse.containsMouse) ? 1.0 : 0.0
                                Behavior on opacity { NumberAnimation { duration: 140 } }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    mouse.accepted = true
                                    appController.toggleTrackLoved(trackRow.trackId)
                                }
                            }
                        }

                        Text {
                            Layout.preferredWidth: 40
                            horizontalAlignment: Text.AlignRight
                            text: trackRow.durationText
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        z: -1
                        onClicked: {
                            if (trackRow.isPlayingTrack) {
                                appController.togglePlayPause()
                            } else {
                                root.playTrackBySourceIndex(trackRow.index)
                            }
                        }
                    }
                }
            }
        }
    }
}
