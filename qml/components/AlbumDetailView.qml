import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// Unified Album Detail View serving BOTH Local Library Albums and Physical Audio CDs:
//  - Default: Dramatic Disc-Draw + Polar Arc Wheel Track Selector (-58 deg .. +58 deg)
//    with -7 deg/track tactile disc follow (NEVER continuously spinning during playback!)
//  - One-click CreamButton switch to classic Flat ListView (persisted; auto-degrades < 780px)
//  - Compact physical CD console under artwork: Play, One-Click Rip, Listen-and-Rip, Tag Editor, Eject,
//    and FLAC|ALAC|WAV micro-segmented pill <-> 3px sleek rip progress bar.
Item {
    id: root

    signal backRequested()
    signal openBookletRequested()
    signal editCdMetadataRequested()
    signal chooseRipFolderRequested()

    readonly property bool isPhysicalCd: appController.isViewingPhysicalCd
    readonly property var activeTrackModel: isPhysicalCd ? cdController.trackModel : trackModel
    readonly property int activeTrackCount: activeTrackModel ? activeTrackModel.count : 0

    readonly property bool canUseArcMode: width >= 780 && height >= 460
    readonly property bool useArcMode: canUseArcMode && (appController.detailTrackLayout !== "flat")
    readonly property bool narrowMode: width < 740
    readonly property int padH: narrowMode ? 18 : 34

    // Multi-disc filter for arc mode (0 = all discs, or specific discNumber)
    property int selectedDiscFilter: 0
    property var arcTrackEntries: []

    // Arc wheel state
    property real targetScrollIndex: 0
    property real smoothScrollIndex: targetScrollIndex
    Behavior on smoothScrollIndex {
        NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
    }
    property real wheelPixelAccum: 0
    property real drawProgress: 0.0
    Behavior on drawProgress {
        NumberAnimation { duration: 500; easing.type: Easing.OutCubic }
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
        drawProgress = 0.0
        Qt.callLater(function() {
            if (root.visible && root.useArcMode) {
                root.drawProgress = 1.0
            }
        })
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

    onVisibleChanged: {
        if (visible) {
            selectedDiscFilter = (appController.selectedAlbumHasMultipleDiscs && appController.selectedDiscNumbers.length > 0)
                                 ? appController.selectedDiscNumbers[0]
                                 : 0
            rebuildArcEntries()
            targetScrollIndex = 0
            focusPlayingTrackIfPresent()
            triggerDiscDrawEntrance()
        } else {
            drawProgress = 0.0
        }
    }

    onUseArcModeChanged: {
        if (visible && useArcMode) {
            rebuildArcEntries()
            triggerDiscDrawEntrance()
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
            root.triggerDiscDrawEntrance()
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
        interval: 145
        repeat: false
        onTriggered: {
            if (root.arcTrackEntries.length > 0) {
                var maxIdx = root.arcTrackEntries.length - 1
                root.targetScrollIndex = Math.max(0, Math.min(maxIdx, Math.round(root.targetScrollIndex)))
            }
        }
    }

    // Pure deep charcoal surface
    Rectangle {
        anchors.fill: parent
        color: "#1B1C1F"
    }

    // =========================================================================
    // TOP UTILITY BAR (Multi-disc selector + Arc <-> Flat Layout CreamButton)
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

        // Physical CD drive badge on top-left when viewing a loaded optical disc
        Rectangle {
            visible: root.isPhysicalCd
            height: 24
            radius: 12
            implicitWidth: cdTopTagRow.implicitWidth + 18
            color: "#148CC4FF"
            border.width: 1
            border.color: "#2A8CC4FF"

            Row {
                id: cdTopTagRow
                anchors.centerIn: parent
                spacing: 6
                SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "disc"; size: 12; color: "#8CC4FF" }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: cdController.driveLetter + (cdController.driveModel !== "" ? (" · " + cdController.driveModel) : "")
                    color: "#B6D8FF"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }
        }

        // Multi-disc switcher pills (for multi-disc albums in Arc mode)
        Row {
            visible: root.useArcMode && appController.selectedAlbumHasMultipleDiscs && appController.selectedDiscNumbers.length > 1
            spacing: 6

            Repeater {
                model: appController.selectedDiscNumbers
                Rectangle {
                    required property var modelData
                    readonly property bool isSelected: root.selectedDiscFilter === modelData
                    height: 24
                    radius: 12
                    width: discPillTxt.implicitWidth + 18
                    color: isSelected ? "#26FFFFFF" : (discPillM.containsMouse ? "#14FFFFFF" : "transparent")
                    border.width: 1
                    border.color: isSelected ? "#38FFFFFF" : "#18FFFFFF"

                    Text {
                        id: discPillTxt
                        anchors.centerIn: parent
                        text: "DISC " + modelData
                        color: isSelected ? "#FFFFFF" : "#8E8E96"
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
    // MODE A: DISC-DRAW + POLAR ARC WHEEL TRACK SELECTOR (Default, width >= 780)
    // =========================================================================
    Item {
        id: arcStage
        visible: root.useArcMode
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 86 // Keep clear above bottom PlayerBar
        clip: true

        // Responsive geometric anchors
        readonly property real coverSize: Math.max(232, Math.min(278, Math.min(width * 0.24, height * 0.43)))
        readonly property real coverLeft: Math.max(28, Math.min(52, width * 0.042))
        readonly property real coverTop: Math.max(54, Math.min(118, (height - coverSize - 178) * 0.44))

        readonly property real discRadius: coverSize * 0.485
        readonly property real discDiameter: discRadius * 2.0
        readonly property real discClosedCenterX: coverLeft + coverSize * 0.5
        // 57% of the metallic disc protrudes past the cover's right edge
        readonly property real discOpenCenterX: coverLeft + coverSize + discRadius * 0.14
        readonly property real discCenterX: discClosedCenterX + (discOpenCenterX - discClosedCenterX) * root.drawProgress
        readonly property real discCenterY: coverTop + coverSize * 0.5

        // Polar track arc radius & angular window (-58 deg .. +58 deg)
        readonly property real arcRadius: discRadius + Math.max(26, coverSize * 0.105)
        readonly property real angleStepDeg: 14.5

        // Smooth wheel interaction covering the entire arc stage (ratchet mouse + precision trackpad)
        WheelHandler {
            id: arcWheelHandler
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                if (root.arcTrackEntries.length <= 1) return
                var maxIdx = root.arcTrackEntries.length - 1
                var deltaY = event.angleDelta.y
                if (Math.abs(deltaY) >= 100) {
                    // Detented mouse wheel: crisp 1-track step per notch
                    var steps = deltaY > 0 ? -1 : 1
                    root.targetScrollIndex = Math.max(0, Math.min(maxIdx, Math.round(root.targetScrollIndex) + steps))
                    snapTimer.stop()
                } else {
                    // High-precision touchpad scroll with smooth inertia & integer snap
                    root.targetScrollIndex = Math.max(0, Math.min(maxIdx, root.targetScrollIndex - deltaY / 92.0))
                    snapTimer.restart()
                }
            }
        }

        // Subtle curved arc guide hairline (faint architectural tick track behind titles)
        Item {
            z: 1
            x: arcStage.discCenterX - arcStage.arcRadius
            y: arcStage.discCenterY - arcStage.arcRadius
            width: arcStage.arcRadius * 2
            height: arcStage.arcRadius * 2
            opacity: root.drawProgress * 0.42

            // Subtle 3-o'clock focus notch indicator
            Rectangle {
                x: parent.width - 6
                y: parent.height * 0.5 - 1
                width: 10
                height: 2
                radius: 1
                color: appController.selectedAccentColor
                opacity: 0.75
            }
        }

        // 1. DRAWN METALLIC OPTICAL DISC (behind static cover, subtle -7 deg/track wheel follow ONLY!)
        OpticalDiscArt {
            id: detailOpticalDisc
            z: 2
            discSize: arcStage.discDiameter
            x: arcStage.discCenterX - arcStage.discRadius
            y: arcStage.discCenterY - arcStage.discRadius
            discRotation: -root.smoothScrollIndex * 7.0
            sheenOpacity: 0.25
            showShadow: true
            shadowOffsetX: 4
            shadowOffsetY: 10
            opacity: Math.min(1.0, root.drawProgress * 1.4)
        }

        // 2. STATIC HIGH-RESOLUTION ALBUM ARTWORK (above disc, crisp physical sleeve edge)
        Item {
            id: arcCoverBox
            z: 6
            x: arcStage.coverLeft
            y: arcStage.coverTop
            width: arcStage.coverSize
            height: arcStage.coverSize

            Rectangle {
                id: arcCoverMask
                anchors.fill: parent
                radius: 8
                visible: false
                layer.enabled: true
            }

            Item {
                id: arcCoverSrc
                anchors.fill: parent
                visible: false
                layer.enabled: true

                Rectangle {
                    anchors.fill: parent
                    color: root.isPhysicalCd ? "#242731" : "#2C2C2E"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: root.isPhysicalCd ? "disc" : "music-note"
                        size: 56
                        color: root.isPhysicalCd ? "#76C8E2FF" : "#58FFFFFF"
                        visible: appController.selectedAlbumCoverUrl === ""
                    }
                }

                Image {
                    anchors.fill: parent
                    source: appController.selectedAlbumCoverUrl
                    fillMode: Image.PreserveAspectCrop
                    mipmap: true
                    smooth: true
                    asynchronous: true
                    visible: appController.selectedAlbumCoverUrl !== ""
                }
            }

            MultiEffect {
                anchors.fill: parent
                source: arcCoverSrc
                maskEnabled: true
                maskSource: arcCoverMask
                shadowEnabled: true
                shadowColor: "#88000000"
                shadowBlur: 0.65
                shadowHorizontalOffset: 4
                shadowVerticalOffset: 10
            }

            Rectangle {
                anchors.fill: parent
                radius: 8
                color: "transparent"
                border.width: 1
                border.color: "#1EFFFFFF"
            }
        }

        // 3. LEFT METADATA & COMPACT CONSOLE BELOW COVER
        ColumnLayout {
            id: arcMetaColumn
            z: 10
            x: arcStage.coverLeft
            y: arcStage.coverTop + arcStage.coverSize + 18
            width: Math.max(arcStage.coverSize + 44, 300)
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: appController.selectedAlbumTitle
                    color: "#F5F5F7"
                    font.pixelSize: 20
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: appController.selectedAlbumArtist
                    color: appController.selectedAccentColor
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: appController.selectedAlbumMetaText
                    color: "#8E8E93"
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                    elide: Text.ElideRight
                }
            }

            // Primary Action Row (Local vs Physical CD)
            Row {
                spacing: 8
                z: 20

                Rectangle {
                    width: 106
                    height: 35
                    radius: 8
                    color: arcPlayMouse.containsMouse ? "#FFFFFF" : "#EBEBF0"

                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        SvgIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "play"
                            size: 13
                            color: "#141416"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "播放"
                            color: "#141416"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        id: arcPlayMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.playAlbumPrimary()
                    }
                }

                // Local album buttons
                CreamButton {
                    visible: !root.isPhysicalCd
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
                    iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                    label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                    iconSize: 16
                    iconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#D6D6DC"
                    activeIconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#FFFFFF"
                    active: appController.selectedAlbumFavorite
                    groupState: detailCreamGroup
                    onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                }

                CreamButton {
                    visible: !root.isPhysicalCd && appController.selectedBookletCount > 0
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
                    iconName: "booklet"
                    label: "内页 · " + appController.selectedBookletCount + " 页"
                    iconSize: 15
                    groupState: detailCreamGroup
                    onClicked: root.openBookletRequested()
                }

                // Physical CD compact action buttons
                CreamButton {
                    visible: root.isPhysicalCd
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
                    iconName: "rip"
                    label: cdController.isRipping ? "取消抓轨" : "无损抓轨"
                    iconSize: 15
                    active: cdController.isRipping
                    hasBadgeDot: cdController.isRipping
                    badgeColor: "#8CC4FF"
                    groupState: detailCreamGroup
                    onClicked: {
                        if (cdController.isRipping) cdController.cancelRip()
                        else cdController.startRip()
                    }
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
                    iconName: "disc"
                    label: cdController.listenAndRipEnabled ? "边听边抓：开" : "边听边抓"
                    iconSize: 15
                    active: cdController.listenAndRipEnabled
                    hasBadgeDot: cdController.listenAndRipEnabled
                    badgeColor: "#6EE7B7"
                    groupState: detailCreamGroup
                    onClicked: cdController.listenAndRipEnabled = !cdController.listenAndRipEnabled
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
                    iconName: "edit-tag"
                    label: "版本与标签"
                    iconSize: 15
                    groupState: detailCreamGroup
                    onClicked: root.editCdMetadataRequested()
                }

                CreamButton {
                    visible: root.isPhysicalCd
                    baseWidth: 35
                    baseHeight: 35
                    meltedHeight: 58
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
                Layout.preferredHeight: 32

                // Idle: FLAC | ALAC | WAV segmented micro-pill + archive directory micro-trigger
                RowLayout {
                    anchors.fill: parent
                    visible: !cdController.isRipping
                    spacing: 8

                    Rectangle {
                        height: 24
                        radius: 12
                        implicitWidth: fmtRow.implicitWidth + 6
                        color: "#12FFFFFF"
                        border.width: 1
                        border.color: "#1CFFFFFF"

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
                                    width: 44
                                    height: 18
                                    radius: 9
                                    color: sel ? "#2EFFFFFF" : (fmtM.containsMouse && avail ? "#16FFFFFF" : "transparent")
                                    opacity: avail ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: sel ? "#FFFFFF" : "#A0A0AA"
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
                        Layout.fillWidth: true
                        text: cdController.ripStatusText !== ""
                              ? cdController.ripStatusText
                              : (cdController.ripOutputRoot !== "" ? "归档目录已就绪" : "首次抓轨选择目录")
                        color: dirM.containsMouse ? "#C8C8D2" : "#787882"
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

                // Active ripping: 3px ultra-slim progress bar + status text
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    spacing: 6
                    visible: cdController.isRipping

                    Rectangle {
                        width: parent.width
                        height: 3
                        radius: 1.5
                        color: "#22FFFFFF"

                        Rectangle {
                            width: parent.width * cdController.ripProgress
                            height: parent.height
                            radius: 1.5
                            color: "#8CC4FF"
                            Behavior on width { NumberAnimation { duration: 160 } }
                        }
                    }

                    Text {
                        width: parent.width
                        text: cdController.ripStatusText
                        color: "#A8D0FF"
                        font.pixelSize: 10
                        font.features: ({ "tnum": 1 })
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // 4. POLAR ARC TRACKLIST (-58 deg .. +58 deg along right circumference of metallic disc)
        Item {
            id: polarTrackLayer
            anchors.fill: parent
            z: 8

            Repeater {
                model: root.arcTrackEntries

                Item {
                    id: arcTrackDelegate
                    required property int index
                    required property var modelData

                    readonly property real delta: index - root.smoothScrollIndex
                    readonly property real thetaDeg: delta * arcStage.angleStepDeg
                    readonly property bool withinWindow: Math.abs(thetaDeg) <= 64.0
                    readonly property real clampedDeg: Math.max(-64.0, Math.min(64.0, thetaDeg))
                    readonly property real thetaRad: clampedDeg * Math.PI / 180.0

                    // 3-o'clock focus highlight factor (1.0 at exact center, 0.0 >= 1 track away)
                    readonly property real focusFactor: Math.max(0.0, 1.0 - Math.abs(delta))
                    readonly property real focusPopX: focusFactor * 18.0
                    readonly property bool isPlayingItem: Boolean(modelData.isPlayingTrack)

                    visible: withinWindow && root.drawProgress > 0.05
                    x: Math.round(arcStage.discCenterX + arcStage.arcRadius * Math.cos(thetaRad) + focusPopX)
                    y: Math.round(arcStage.discCenterY + arcStage.arcRadius * Math.sin(thetaRad) - height * 0.5)
                    width: Math.max(200, Math.min(460, arcStage.width - x - root.padH))
                    height: 44
                    z: Math.round(focusFactor * 50)
                    transformOrigin: Item.Left
                    scale: 0.96 + focusFactor * 0.06
                    opacity: Math.max(0.14, 1.0 - Math.abs(delta) * 0.19) * root.drawProgress

                    Rectangle {
                        anchors.fill: parent
                        radius: 10
                        color: arcTrackDelegate.isPlayingItem
                               ? "#20FFFFFF"
                               : (arcItemMouse.containsMouse
                                  ? "#16FFFFFF"
                                  : (arcTrackDelegate.focusFactor > 0.55 ? "#12FFFFFF" : "transparent"))
                        border.width: (arcTrackDelegate.focusFactor > 0.65 || arcTrackDelegate.isPlayingItem) ? 1 : 0
                        border.color: arcTrackDelegate.isPlayingItem
                                      ? Qt.rgba(Qt.color(appController.selectedAccentColor).r,
                                                Qt.color(appController.selectedAccentColor).g,
                                                Qt.color(appController.selectedAccentColor).b, 0.45)
                                      : "#1EFFFFFF"
                        Behavior on color { ColorAnimation { duration: 130 } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            // Track number or active play/pause glyph
                            Item {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22

                                SvgIcon {
                                    anchors.centerIn: parent
                                    visible: arcTrackDelegate.isPlayingItem
                                    name: appController.isPlaying ? "pause" : "play"
                                    size: 13
                                    color: appController.selectedAccentColor
                                }

                                Text {
                                    anchors.centerIn: parent
                                    visible: !arcTrackDelegate.isPlayingItem
                                    text: (arcTrackDelegate.modelData.trackNumber > 0
                                           ? arcTrackDelegate.modelData.trackNumber
                                           : (arcTrackDelegate.modelData.sourceIndex + 1))
                                          .toString().padStart(2, "0")
                                    color: arcTrackDelegate.focusFactor > 0.55 ? "#C4C6D0" : "#6E707A"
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
                                           ? "#FFFFFF"
                                           : "#D4D4DC"
                                    font.pixelSize: 13
                                    font.weight: (arcTrackDelegate.isPlayingItem || arcTrackDelegate.focusFactor > 0.55)
                                                 ? Font.DemiBold
                                                 : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: arcTrackDelegate.modelData.artist
                                    color: "#8E8E96"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    visible: arcTrackDelegate.modelData.artist !== "" &&
                                             arcTrackDelegate.modelData.artist !== appController.selectedAlbumArtist
                                }
                            }

                            // Single-track love heart (for local library tracks)
                            Item {
                                visible: !root.isPhysicalCd
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24

                                SvgIcon {
                                    anchors.centerIn: parent
                                    name: arcTrackDelegate.modelData.isLoved ? "heart-filled" : "heart-outline"
                                    size: 13
                                    color: arcTrackDelegate.modelData.isLoved ? "#FA4B66" : "#8E8E93"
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
                                color: arcTrackDelegate.focusFactor > 0.55 ? "#B4B6C0" : "#767882"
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

        // Subtle bottom-right wheel hint (fades unobtrusively)
        Text {
            visible: root.arcTrackEntries.length > 5
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: root.padH
            anchors.bottomMargin: 16
            text: "滚轮沿光盘弧线选曲 · " + (Math.round(root.smoothScrollIndex) + 1) + " / " + root.arcTrackEntries.length
            color: "#5C5E68"
            font.pixelSize: 11
            font.features: ({ "tnum": 1 })
        }
    }

    // =========================================================================
    // MODE B: TRADITIONAL FLAT LISTVIEW (Manual toggle OR window < 780px)
    // =========================================================================
    ColumnLayout {
        visible: !root.useArcMode
        anchors.fill: parent
        anchors.leftMargin: root.padH
        anchors.rightMargin: root.padH
        anchors.topMargin: root.canUseArcMode ? 52 : 18
        spacing: 20

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: root.narrowMode ? 1 : 2
            columnSpacing: 40
            rowSpacing: 18

            // Album Header & Actions Panel
            Item {
                Layout.preferredWidth: root.narrowMode ? -1 : 284
                Layout.maximumWidth: root.narrowMode ? 9999 : 300
                Layout.fillWidth: root.narrowMode
                Layout.preferredHeight: root.narrowMode ? narrowHeaderCol.implicitHeight : wideHeaderCol.implicitHeight
                Layout.alignment: Qt.AlignTop

                // Wide Sidebar Column
                ColumnLayout {
                    id: wideHeaderCol
                    visible: !root.narrowMode
                    width: parent.width
                    spacing: 16

                    Item {
                        Layout.preferredWidth: 280
                        Layout.preferredHeight: 280

                        Rectangle {
                            id: wideMask
                            anchors.fill: parent
                            radius: 8
                            visible: false
                            layer.enabled: true
                        }

                        Item {
                            id: wideCoverSrc
                            anchors.fill: parent
                            visible: false
                            layer.enabled: true

                            Rectangle {
                                anchors.fill: parent
                                color: root.isPhysicalCd ? "#242731" : "#2C2C2E"
                                SvgIcon {
                                    anchors.centerIn: parent
                                    name: root.isPhysicalCd ? "disc" : "music-note"
                                    size: 56
                                    color: root.isPhysicalCd ? "#76C8E2FF" : "#58FFFFFF"
                                    visible: appController.selectedAlbumCoverUrl === ""
                                }
                            }

                            Image {
                                anchors.fill: parent
                                source: appController.selectedAlbumCoverUrl
                                fillMode: Image.PreserveAspectCrop
                                mipmap: true
                                smooth: true
                                asynchronous: true
                                visible: appController.selectedAlbumCoverUrl !== ""
                            }
                        }

                        MultiEffect {
                            anchors.fill: parent
                            source: wideCoverSrc
                            maskEnabled: true
                            maskSource: wideMask
                            shadowEnabled: true
                            shadowColor: "#75000000"
                            shadowBlur: 0.65
                            shadowVerticalOffset: 10
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 8
                            color: "transparent"
                            border.width: 1
                            border.color: "#18FFFFFF"
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumTitle
                            color: "#F5F5F7"
                            font.pixelSize: 22
                            font.weight: Font.Bold
                            wrapMode: Text.Wrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumArtist
                            color: appController.selectedAccentColor
                            font.pixelSize: 15
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumMetaText
                            color: "#8E8E93"
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    Row {
                        Layout.fillWidth: true
                        spacing: 8
                        z: 20

                        Rectangle {
                            width: 106
                            height: 36
                            radius: 8
                            color: playAllMouse.containsMouse ? "#FFFFFF" : "#EBEBF0"

                            Row {
                                anchors.centerIn: parent
                                spacing: 7
                                SvgIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "play"
                                    size: 14
                                    color: "#141416"
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "播放"
                                    color: "#141416"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: playAllMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.playAlbumPrimary()
                            }
                        }

                        CreamButton {
                            visible: !root.isPhysicalCd
                            baseWidth: 36
                            baseHeight: 36
                            meltedHeight: 60
                            iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                            label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                            iconSize: 17
                            iconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#D6D6DC"
                            activeIconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#FFFFFF"
                            active: appController.selectedAlbumFavorite
                            groupState: detailCreamGroup
                            onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                        }

                        CreamButton {
                            visible: !root.isPhysicalCd && appController.selectedBookletCount > 0
                            baseWidth: 36
                            baseHeight: 36
                            meltedHeight: 60
                            iconName: "booklet"
                            label: "内页 · " + appController.selectedBookletCount + " 页"
                            iconSize: 16
                            groupState: detailCreamGroup
                            onClicked: root.openBookletRequested()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 36; baseHeight: 36; meltedHeight: 60
                            iconName: "rip"
                            label: cdController.isRipping ? "取消抓轨" : "无损抓轨"
                            iconSize: 15
                            active: cdController.isRipping
                            groupState: detailCreamGroup
                            onClicked: cdController.isRipping ? cdController.cancelRip() : cdController.startRip()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 36; baseHeight: 36; meltedHeight: 60
                            iconName: "disc"
                            label: "边听边抓"
                            iconSize: 15
                            active: cdController.listenAndRipEnabled
                            hasBadgeDot: cdController.listenAndRipEnabled
                            badgeColor: "#6EE7B7"
                            groupState: detailCreamGroup
                            onClicked: cdController.listenAndRipEnabled = !cdController.listenAndRipEnabled
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 36; baseHeight: 36; meltedHeight: 60
                            iconName: "edit-tag"
                            label: "版本与标签"
                            iconSize: 15
                            groupState: detailCreamGroup
                            onClicked: root.editCdMetadataRequested()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 36; baseHeight: 36; meltedHeight: 60
                            iconName: "eject"
                            label: "弹出光盘"
                            iconSize: 15
                            enabledBtn: !cdController.isEjecting
                            groupState: detailCreamGroup
                            onClicked: cdController.ejectDisc()
                        }
                    }

                    // Physical CD format / 3px rip bar in flat wide mode
                    Item {
                        visible: root.isPhysicalCd
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30

                        Row {
                            visible: !cdController.isRipping
                            spacing: 6
                            Repeater {
                                model: ["flac", "alac", "wav"]
                                Rectangle {
                                    required property string modelData
                                    readonly property bool sel: cdController.ripFormat === modelData
                                    width: 48; height: 22; radius: 11
                                    color: sel ? "#28FFFFFF" : "#10FFFFFF"
                                    border.width: 1; border.color: sel ? "#40FFFFFF" : "#18FFFFFF"
                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.toUpperCase()
                                        color: sel ? "#FFFFFF" : "#9A9AA4"
                                        font.pixelSize: 10
                                        font.weight: sel ? Font.DemiBold : Font.Normal
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: cdController.ripFormat = modelData
                                    }
                                }
                            }
                        }

                        Column {
                            visible: cdController.isRipping
                            width: parent.width
                            spacing: 5
                            Rectangle {
                                width: parent.width; height: 3; radius: 1.5; color: "#22FFFFFF"
                                Rectangle { width: parent.width * cdController.ripProgress; height: 3; radius: 1.5; color: "#8CC4FF" }
                            }
                            Text { text: cdController.ripStatusText; color: "#A8D0FF"; font.pixelSize: 10 }
                        }
                    }
                }

                // Narrow Compact Header (width < 740, works cleanly down to 380px)
                ColumnLayout {
                    id: narrowHeaderCol
                    visible: root.narrowMode
                    width: parent.width
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        Item {
                            Layout.preferredWidth: 108
                            Layout.preferredHeight: 108

                            Rectangle {
                                id: narrowMask
                                anchors.fill: parent
                                radius: 6
                                visible: false
                                layer.enabled: true
                            }

                            Item {
                                id: narrowCoverSrc
                                anchors.fill: parent
                                visible: false
                                layer.enabled: true

                                Rectangle {
                                    anchors.fill: parent
                                    color: root.isPhysicalCd ? "#242731" : "#2C2C2E"
                                    SvgIcon {
                                        anchors.centerIn: parent
                                        name: root.isPhysicalCd ? "disc" : "music-note"
                                        size: 32
                                        color: root.isPhysicalCd ? "#76C8E2FF" : "#58FFFFFF"
                                        visible: appController.selectedAlbumCoverUrl === ""
                                    }
                                }

                                Image {
                                    anchors.fill: parent
                                    source: appController.selectedAlbumCoverUrl
                                    fillMode: Image.PreserveAspectCrop
                                    mipmap: true
                                    smooth: true
                                    asynchronous: true
                                    visible: appController.selectedAlbumCoverUrl !== ""
                                }
                            }

                            MultiEffect {
                                anchors.fill: parent
                                source: narrowCoverSrc
                                maskEnabled: true
                                maskSource: narrowMask
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: 6
                                color: "transparent"
                                border.width: 1
                                border.color: "#18FFFFFF"
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumTitle
                                color: "#F5F5F7"
                                font.pixelSize: 18
                                font.weight: Font.Bold
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumArtist
                                color: appController.selectedAccentColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumMetaText
                                color: "#8E8E93"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                font.features: ({ "tnum": 1 })
                            }
                        }
                    }

                    Row {
                        Layout.fillWidth: true
                        spacing: 8
                        z: 20

                        Rectangle {
                            width: 100
                            height: 34
                            radius: 8
                            color: narrowPlayMouse.containsMouse ? "#FFFFFF" : "#EBEBF0"

                            Row {
                                anchors.centerIn: parent
                                spacing: 6
                                SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "play"; size: 13; color: "#141416" }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: "播放"; color: "#141416"; font.pixelSize: 13; font.weight: Font.DemiBold }
                            }

                            MouseArea {
                                id: narrowPlayMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.playAlbumPrimary()
                            }
                        }

                        CreamButton {
                            visible: !root.isPhysicalCd
                            baseWidth: 34; baseHeight: 34; meltedHeight: 58
                            iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                            label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                            iconSize: 16
                            iconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#D6D6DC"
                            activeIconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#FFFFFF"
                            active: appController.selectedAlbumFavorite
                            groupState: detailCreamGroup
                            onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                        }

                        CreamButton {
                            visible: !root.isPhysicalCd && appController.selectedBookletCount > 0
                            baseWidth: 34; baseHeight: 34; meltedHeight: 58
                            iconName: "booklet"
                            label: "内页 · " + appController.selectedBookletCount + " 页"
                            iconSize: 16
                            groupState: detailCreamGroup
                            onClicked: root.openBookletRequested()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 34; baseHeight: 34; meltedHeight: 58
                            iconName: "rip"
                            label: cdController.isRipping ? "取消抓轨" : "无损抓轨"
                            iconSize: 15
                            active: cdController.isRipping
                            groupState: detailCreamGroup
                            onClicked: cdController.isRipping ? cdController.cancelRip() : cdController.startRip()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 34; baseHeight: 34; meltedHeight: 58
                            iconName: "edit-tag"
                            label: "版本与标签"
                            iconSize: 15
                            groupState: detailCreamGroup
                            onClicked: root.editCdMetadataRequested()
                        }

                        CreamButton {
                            visible: root.isPhysicalCd
                            baseWidth: 34; baseHeight: 34; meltedHeight: 58
                            iconName: "eject"
                            label: "弹出光盘"
                            iconSize: 15
                            enabledBtn: !cdController.isEjecting
                            groupState: detailCreamGroup
                            onClicked: cdController.ejectDisc()
                        }
                    }
                }
            }

            // Strict Album-Order Tracklist with multi-disc DISC section headers
            ListView {
                id: trackListView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.activeTrackModel
                spacing: 2
                bottomMargin: 104
                boundsBehavior: Flickable.StopAtBounds

                section.property: appController.selectedAlbumHasMultipleDiscs ? "discNumber" : ""
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: trackListView.width - 4
                    height: 32

                    RowLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 5
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        Text {
                            text: "DISC " + section
                            color: "#76767E"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.5
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#12FFFFFF"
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
                    height: 48
                    radius: 8
                    color: isPlayingTrack
                           ? "#18FFFFFF"
                           : (rowMouse.containsMouse ? "#0EFFFFFF" : "transparent")
                    Behavior on color { ColorAnimation { duration: 120 } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 12

                        Item {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24

                            SvgIcon {
                                anchors.centerIn: parent
                                visible: trackRow.isPlayingTrack
                                name: appController.isPlaying ? "pause" : "play"
                                size: 13
                                color: appController.selectedAccentColor
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: !trackRow.isPlayingTrack
                                text: trackRow.trackNumber > 0 ? trackRow.trackNumber : (trackRow.index + 1)
                                color: "#76767E"
                                font.pixelSize: 12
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
                                color: trackRow.isPlayingTrack ? "#FFFFFF" : "#ECECF0"
                                font.pixelSize: 13
                                font.weight: trackRow.isPlayingTrack ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: trackRow.artist
                                color: "#8E8E93"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                visible: trackRow.artist !== appController.selectedAlbumArtist
                            }
                        }

                        Text {
                            visible: !root.narrowMode && trackRow.qualityBadge !== ""
                            text: trackRow.qualityBadge
                            color: "#6C6C72"
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }

                        Item {
                            visible: !root.isPhysicalCd
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28

                            SvgIcon {
                                anchors.centerIn: parent
                                name: trackRow.isLoved ? "heart-filled" : "heart-outline"
                                size: 14
                                color: trackRow.isLoved ? "#FA4B66" : "#8E8E93"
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
                            Layout.preferredWidth: 42
                            horizontalAlignment: Text.AlignRight
                            text: trackRow.durationText
                            color: "#8E8E93"
                            font.pixelSize: 12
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
