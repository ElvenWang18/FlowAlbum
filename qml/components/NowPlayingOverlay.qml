import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window

Item {
    id: root

    property bool opened: false
    property Window hostWindow: null
    property real heroOriginX: 18
    property real heroOriginY: 740
    property real heroOriginSize: 40
    property bool hasHeroOrigin: false
    signal closeRequested()
    signal openBookletRequested()

    // Continuous 0..1 Hero Spatial Expansion progress (OutQuint 320ms on close for instant macOS snap-back)
    property real openProgress: opened ? 1.0 : 0.0
    Behavior on openProgress {
        NumberAnimation {
            duration: root.opened ? 460 : 320
            easing.type: Easing.OutQuint
        }
    }

    readonly property bool isHeroFlightActive: hasHeroOrigin && openProgress > 0.005 && openProgress < 0.992
    readonly property real backdropReveal: Math.min(1.0, openProgress * 1.48)
    readonly property real stageReveal: Math.max(0.0, Math.min(1.0, (openProgress - 0.34) / 0.66))
    readonly property real chromeReveal: Math.max(0.0, Math.min(1.0, (openProgress - 0.40) / 0.60))

    property bool userScrolling: false
    property bool topBarVisible: true
    property bool toolsOpen: false
    property int toolsTab: 0 // 0 = 搜索与切换歌词, 1 = 调校与偏好
    property bool draggingSeek: false
    property real dragSeekMs: 0

    // Master VSync physics clock & spring settle window (zero CPU when paused & settled)
    property real animClockSec: 0.0
    property real _settleRemaining: 0.0
    property bool _wordSweepShaderReady: false

    // Cascade wave spring scroll state
    property int cascadeWaveId: 0
    property real cascadeWaveTime: -10.0
    property int cascadeWaveDir: 1
    property int _prevActiveLineIndex: -1

    // Critically-damped silky auto-follow scroll state
    property bool _autoScrollActive: false
    property real _autoScrollTargetY: 0.0
    property real _autoScrollVel: 0.0

    // Inertial smooth mouse-wheel scroll state
    property bool _wheelScrollActive: false
    property real _wheelTargetY: 0.0

    signal physicsTick(real dt, real clockSec)

    readonly property bool narrowMode: width < 760
    readonly property bool showLyricsColumn: lyricModel.hasLyrics && !lyricModel.isInstrumental
    readonly property bool blurPrefEnabled: appController.lyricBlurEnabled === undefined
                                            ? true
                                            : Boolean(appController.lyricBlurEnabled)
    readonly property string volumeIconName: (appController.isMuted || appController.volume <= 0.01)
                                             ? "volume-mute"
                                             : (appController.volume < 0.5 ? "volume-low" : "volume-high")

    // =========================================================================
    // ANALYTIC HERO COVER TARGET (zero frame-1 mapToItem jump!)
    // =========================================================================
    readonly property real _stageTop: 62
    readonly property real _stageBottom: narrowMode ? 94 : 32
    readonly property real _stageSide: narrowMode ? 20 : Math.max(36, width * 0.055)
    readonly property real _stageW: Math.max(0, width - _stageSide * 2)
    readonly property real _stageH: Math.max(0, height - _stageTop - _stageBottom)

    readonly property real _analyticWideLeftW: Math.min(390, Math.max(280, _stageW * 0.35))
    readonly property real _analyticPureLeftW: Math.min(420, Math.max(300, _stageW * 0.40))
    readonly property real _analyticLeftW: showLyricsColumn ? _analyticWideLeftW : _analyticPureLeftW
    readonly property real _analyticWideCoverSz: showLyricsColumn
                                                 ? Math.min(_analyticWideLeftW, Math.max(230, _stageH * 0.45))
                                                 : Math.min(_analyticPureLeftW, Math.max(260, _stageH * 0.52))
    readonly property real _analyticMiniCenterCover: Math.max(160, Math.min(260, _stageW - 56, _stageH - 96))
    readonly property real _analyticLeftColHeight: leftInner.implicitHeight > 0
                                                   ? leftInner.implicitHeight
                                                   : (_analyticWideCoverSz + (showLyricsColumn ? 234 : 278))

    readonly property real targetCoverSize: narrowMode
                                            ? (showLyricsColumn ? 44 : _analyticMiniCenterCover)
                                            : _analyticWideCoverSz
    readonly property real targetCoverRadius: (narrowMode && showLyricsColumn) ? 6 : 10
    readonly property real targetCoverX: {
        if (narrowMode) {
            return showLyricsColumn
                   ? 14
                   : (_stageSide + (_stageW - _analyticMiniCenterCover) * 0.5)
        }
        var colX = showLyricsColumn ? 0 : Math.round((_stageW - _analyticLeftW) * 0.5)
        return _stageSide + colX + (_analyticLeftW - _analyticWideCoverSz) * 0.5
    }
    readonly property real targetCoverY: {
        if (narrowMode) {
            return showLyricsColumn
                   ? 9
                   : (_stageTop + (_stageH - (_analyticMiniCenterCover + 42)) * 0.5)
        }
        return _stageTop + (_stageH - _analyticLeftColHeight) * 0.5
    }

    // Subtle 280ms crossfade cover component (strictly static, NEVER rotates)
    component CrossfadeCover: Item {
        id: cf
        property string sourceUrl: ""
        property real radius: 10
        property int decodeSize: 768
        property int fallbackIconSize: 64
        property bool shadowEnabled: false
        property color shadowColor: "#A0000000"
        property real shadowBlur: 0.9
        property real shadowVerticalOffset: 18

        property string _urlA: ""
        property string _urlB: ""
        property bool _showingA: true
        property bool _bootstrapped: false

        onSourceUrlChanged: {
            if (!_bootstrapped) {
                _urlA = sourceUrl
                _urlB = sourceUrl
                _bootstrapped = true
                return
            }
            if (_showingA) {
                if (_urlA === sourceUrl) return
                _urlB = sourceUrl
                _showingA = false
            } else {
                if (_urlB === sourceUrl) return
                _urlA = sourceUrl
                _showingA = true
            }
        }
        Component.onCompleted: {
            if (!_bootstrapped) {
                _urlA = sourceUrl
                _urlB = sourceUrl
                _bootstrapped = true
            }
        }

        RoundedCoverArt {
            anchors.fill: parent
            sourceUrl: cf._urlA
            radius: cf.radius
            fallbackColor: "#2C2C2E"
            fallbackIcon: "music-note"
            fallbackIconSize: cf.fallbackIconSize
            fallbackIconColor: "#58FFFFFF"
            decodeSize: cf.decodeSize
            shadowEnabled: cf.shadowEnabled
            shadowColor: cf.shadowColor
            shadowBlur: cf.shadowBlur
            shadowVerticalOffset: cf.shadowVerticalOffset
            opacity: cf._showingA ? 1.0 : 0.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 280; easing.type: Easing.OutCubic } }
        }

        RoundedCoverArt {
            anchors.fill: parent
            sourceUrl: cf._urlB
            radius: cf.radius
            fallbackColor: "#2C2C2E"
            fallbackIcon: "music-note"
            fallbackIconSize: cf.fallbackIconSize
            fallbackIconColor: "#58FFFFFF"
            decodeSize: cf.decodeSize
            shadowEnabled: cf.shadowEnabled
            shadowColor: cf.shadowColor
            shadowBlur: cf.shadowBlur
            shadowVerticalOffset: cf.shadowVerticalOffset
            opacity: cf._showingA ? 0.0 : 1.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 280; easing.type: Easing.OutCubic } }
        }
    }

    QtObject {
        id: overlayCreamGroup
        property var meltedButton: null
    }

    visible: opened || openProgress > 0.005
    enabled: opened

    function requestPhysicsWake(durationSec) {
        if (durationSec > _settleRemaining) {
            _settleRemaining = durationSec
        }
    }

    function prefillSearchQuery() {
        var q = (appController.playingTrackTitle + " " + appController.playingTrackArtist).trim()
        lyricSearchInput.text = q
    }

    function currentChineseModeKey() {
        var m = appController.lyricChineseMode
        if (m === undefined || m === null) return "original"
        if (typeof m === "number") {
            if (m === 1) return "simplified"
            if (m === 2) return "traditional"
            return "original"
        }
        return String(m)
    }

    function setChineseModeKey(key) {
        if (appController.lyricChineseMode === undefined) return
        if (typeof appController.lyricChineseMode === "number") {
            appController.lyricChineseMode = (key === "simplified" ? 1 : (key === "traditional" ? 2 : 0))
        } else {
            appController.lyricChineseMode = key
        }
    }

    onOpenedChanged: {
        if (opened) {
            userScrolling = false
            _wheelScrollActive = false
            toolsOpen = false
            wakeTopBar()
            requestPhysicsWake(1.0)
            appController.syncLyricClock()
            Qt.callLater(function() { scrollToActiveLine(true) })
        } else {
            toolsOpen = false
            _wheelScrollActive = false
            _autoScrollActive = false
            _autoScrollVel = 0.0
        }
    }

    onToolsOpenChanged: {
        if (toolsOpen) {
            prefillSearchQuery()
        } else {
            lyricSearchInput.focus = false
        }
    }

    function wakeTopBar() {
        topBarVisible = true
        idleTopTimer.restart()
    }

    function scrollToActiveLine(immediate) {
        if (!lyricModel.isSynced || lyricModel.activeLineIndex < 0) return
        var idx = lyricModel.activeLineIndex
        lyricList.currentIndex = idx
        var item = lyricList.itemAtIndex(idx)
        if (!item) {
            lyricList.positionViewAtIndex(idx, ListView.Center)
            item = lyricList.itemAtIndex(idx)
        }
        if (item) {
            var minY = -lyricList.topMargin
            var maxY = Math.max(minY, lyricList.contentHeight - lyricList.height + lyricList.bottomMargin)
            var anchorOffset = lyricList.height * 0.36
            var target = Math.max(minY, Math.min(maxY, item.y - anchorOffset))
            if (immediate || Math.abs(target - lyricList.contentY) > lyricList.height * 1.4) {
                lyricList.contentY = target
                _autoScrollTargetY = target
                _autoScrollVel = 0.0
                _autoScrollActive = false
            } else {
                _autoScrollTargetY = target
                _autoScrollActive = true
                requestPhysicsWake(1.2)
            }
        }
    }

    function engageUserScroll() {
        if (!lyricModel.isSynced) return
        _autoScrollActive = false
        _autoScrollVel = 0.0
        userScrolling = true
        resumeFollowTimer.restart()
    }

    function resumeAutoFollow() {
        resumeFollowTimer.stop()
        _wheelScrollActive = false
        userScrolling = false
        scrollToActiveLine(false)
    }

    function toggleHostMaximize() {
        if (!hostWindow) return
        if (hostWindow.visibility === Window.Maximized) hostWindow.showNormal()
        else hostWindow.showMaximized()
    }

    // 3s stillness hides top bar gracefully in wide mode while playing
    Timer {
        id: idleTopTimer
        interval: 3000
        onTriggered: {
            if (root.opened && !root.narrowMode && appController.isPlaying && !root.toolsOpen && !wideTopHover.hovered) {
                root.topBarVisible = false
            }
        }
    }

    // 4.5s anti-scroll-hijack release timer
    Timer {
        id: resumeFollowTimer
        interval: 4500
        onTriggered: root.resumeAutoFollow()
    }

    Connections {
        target: appController
        function onPlaybackStateChanged() {
            root.requestPhysicsWake(0.95)
        }
        function onPlaybackInfoChanged() {
            if (root.toolsOpen) {
                root.prefillSearchQuery()
            }
            root.requestPhysicsWake(0.95)
        }
    }

    Connections {
        target: lyricModel
        function onActiveLineChanged() {
            var nextIdx = lyricModel.activeLineIndex
            if (root.opened && lyricModel.isSynced && nextIdx >= 0) {
                if (!root.userScrolling) {
                    var delta = nextIdx - root._prevActiveLineIndex
                    if (root._prevActiveLineIndex >= 0 && delta !== 0 && Math.abs(delta) <= 4) {
                        root.cascadeWaveDir = delta > 0 ? 1 : -1
                        root.cascadeWaveTime = root.animClockSec
                        root.cascadeWaveId += 1
                    }
                    root.scrollToActiveLine(false)
                }
                root.requestPhysicsWake(1.2)
            }
            root._prevActiveLineIndex = nextIdx
        }
        function onDocumentChanged() {
            root.userScrolling = false
            root._wheelScrollActive = false
            root._autoScrollActive = false
            root._autoScrollVel = 0.0
            root._prevActiveLineIndex = lyricModel.activeLineIndex
            resumeFollowTimer.stop()
            root.requestPhysicsWake(0.8)
            Qt.callLater(function() { root.scrollToActiveLine(true) })
        }
    }

    // Single centralized VSync 60fps physics + lyric sweep clock + silky auto-follow & inertial wheel
    FrameAnimation {
        id: masterPhysicsAnim
        running: root.opened && (appController.isPlaying || root._settleRemaining > 0.0 || root._wheelScrollActive || root._autoScrollActive)
        onTriggered: {
            var dt = Math.min(Math.max(frameTime, 0.001), 0.033)
            root.animClockSec += dt
            if (!appController.isPlaying && root._settleRemaining > 0.0) {
                root._settleRemaining = Math.max(0.0, root._settleRemaining - dt)
            }
            if (appController.isPlaying) {
                appController.syncLyricClock()
            }
            if (root._wheelScrollActive && root.userScrolling) {
                var diff = root._wheelTargetY - lyricList.contentY
                if (Math.abs(diff) < 0.35) {
                    lyricList.contentY = root._wheelTargetY
                    root._wheelScrollActive = false
                } else {
                    var ease = 1.0 - Math.exp(-14.0 * dt)
                    lyricList.contentY += diff * ease
                }
            } else if (root._autoScrollActive && !root.userScrolling && lyricModel.isSynced) {
                // Critically-damped silk glide (stiffness=42, damping=13 -> zeta=1.003, zero bounce!)
                var curItem = lyricList.itemAtIndex(lyricModel.activeLineIndex)
                if (curItem) {
                    var minY = -lyricList.topMargin
                    var maxY = Math.max(minY, lyricList.contentHeight - lyricList.height + lyricList.bottomMargin)
                    root._autoScrollTargetY = Math.max(minY, Math.min(maxY, curItem.y - lyricList.height * 0.36))
                }
                var sDiff = root._autoScrollTargetY - lyricList.contentY
                if (Math.abs(sDiff) < 0.25 && Math.abs(root._autoScrollVel) < 0.8) {
                    lyricList.contentY = root._autoScrollTargetY
                    root._autoScrollVel = 0.0
                    root._autoScrollActive = false
                } else {
                    var sSteps = dt > 0.017 ? 2 : 1
                    var sh = dt / sSteps
                    for (var si = 0; si < sSteps; ++si) {
                        var sAccel = 42.0 * (root._autoScrollTargetY - lyricList.contentY) - 13.0 * root._autoScrollVel
                        root._autoScrollVel += sAccel * sh
                        lyricList.contentY += root._autoScrollVel * sh
                    }
                }
            }
            root.physicsTick(dt, root.animClockSec)
        }
    }

    // Lightweight 2x2 shader probe to guarantee safe graceful fallback if .qsb is unavailable
    Rectangle {
        id: wordSweepShaderProbe
        width: 2
        height: 2
        opacity: 0.001
        color: "#01FFFFFF"
        visible: root.visible
        layer.enabled: true
        layer.samplerName: "uSource"
        layer.effect: ShaderEffect {
            property variant uSource
            property real uProgress: 0.5
            property real uGlowStrength: 0.2
            property color uActiveColor: "#FFFFFF"
            property color uBaseColor: "#58FFFFFF"
            property vector2d uTexelSize: Qt.vector2d(0.02, 0.02)
            fragmentShader: "qrc:/shaders/lyric_word_sweep.frag.qsb"
            Component.onCompleted: root._wordSweepShaderReady = (status === ShaderEffect.Compiled)
            onStatusChanged: root._wordSweepShaderReady = (status === ShaderEffect.Compiled)
        }
    }

    FileDialog {
        id: lyricFileDialog
        title: "导入本地歌词文件"
        nameFilters: ["歌词文件 (*.ttml *.yrc *.elrc *.lrc *.txt)", "所有文件 (*)"]
        onAccepted: appController.importLyricFile(selectedFile)
    }

    // Velvet Apple Music Fluid Backdrop (redundant black scrim removed so velvet tones shine cleanly)
    Item {
        anchors.fill: parent
        opacity: root.backdropReveal
        scale: 1.04 - 0.04 * root.openProgress
        transformOrigin: Item.Center

        FluidBackdrop {
            anchors.fill: parent
            color0: appController.playingAccentColor
            color1: appController.playingSecondaryColor
            color2: appController.playingHighlightColor
            color3: appController.playingAmbientColor
            playing: appController.isPlaying
            active: root.visible
            intensity: 0.94
        }
    }

    HoverHandler {
        onPointChanged: root.wakeTopBar()
    }

    // =========================================================================
    // NARROW MODE TOP HEADER (width < 760, Apple Music mini lyric window style)
    // =========================================================================
    Item {
        id: narrowTopBar
        visible: root.narrowMode
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 62
        z: 30
        opacity: root.chromeReveal

        MouseArea {
            anchors.fill: parent
            onPressed: { if (root.hostWindow) root.hostWindow.startSystemMove() }
            onDoubleClicked: root.toggleHostMaximize()
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 10

            // 44x44 Static mini cover with subtle 280ms track crossfade
            Item {
                id: narrowTopCoverAnchor
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                opacity: (root.isHeroFlightActive && root.narrowMode && root.showLyricsColumn) ? 0.0 : 1.0

                CrossfadeCover {
                    anchors.fill: parent
                    sourceUrl: appController.playingCoverUrl
                    radius: 6
                    decodeSize: 96
                    fallbackIconSize: 20
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "transparent"
                    border.width: 1
                    border.color: "#22FFFFFF"
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: appController.playingTrackTitle
                    color: "#FFFFFF"
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: appController.playingTrackArtist + " — " + appController.playingAlbumTitle
                    color: "#B4B4BC"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            Row {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 15
                spacing: 4
                z: 20

                CreamButton {
                    visible: appController.playingBookletCount > 0
                    baseWidth: 28; baseHeight: 28; meltedHeight: 52
                    iconName: "booklet"; label: "内页扫图"; iconSize: 15
                    groupState: overlayCreamGroup
                    onClicked: root.openBookletRequested()
                }

                CreamButton {
                    baseWidth: 28; baseHeight: 28; meltedHeight: 52
                    iconName: "tune"; label: "歌词工具"; iconSize: 15
                    active: root.toolsOpen
                    hasBadgeDot: lyricModel.offsetMs !== 0
                    badgeColor: "#8CC4FF"
                    groupState: overlayCreamGroup
                    onClicked: root.toolsOpen = !root.toolsOpen
                }

                CreamButton {
                    baseWidth: 28; baseHeight: 28; meltedHeight: 52
                    iconName: "chevron-down"; label: "收起歌词"; iconSize: 16
                    groupState: overlayCreamGroup
                    onClicked: root.closeRequested()
                }

                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: nCloseMouse.containsMouse ? "#D93848" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 13; color: "#E5E5EA" }
                    MouseArea {
                        id: nCloseMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { if (root.hostWindow) root.hostWindow.close() }
                    }
                }
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: "#14FFFFFF"
        }
    }

    // =========================================================================
    // WIDE STAGE & NARROW PURE-MUSIC STAGE
    // =========================================================================
    Item {
        id: wideStage
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: root._stageTop
        anchors.bottomMargin: root._stageBottom
        anchors.leftMargin: root._stageSide
        anchors.rightMargin: root._stageSide

        // Fixed layout geometry (decoupled from animated leftColumn transform so lyrics never jitter!)
        readonly property real wideLeftColWidth: Math.min(390, Math.max(280, width * 0.35))
        readonly property real pureLeftColWidth: Math.min(420, Math.max(300, width * 0.40))
        readonly property real leftColWidth: root.showLyricsColumn ? wideLeftColWidth : pureLeftColWidth
        readonly property real coverSize: root.showLyricsColumn
                                          ? Math.min(wideLeftColWidth, Math.max(230, height * 0.45))
                                          : Math.min(pureLeftColWidth, Math.max(260, height * 0.52))
        readonly property real wideGap: Math.max(40, width * 0.055)
        readonly property real fixedLyricsX: root.narrowMode ? 0 : (wideLeftColWidth + wideGap)
        readonly property real fixedLyricsWidth: root.narrowMode ? width : Math.max(120, width - fixedLyricsX)

        // Wide Mode Left Column (glides horizontally to center via Translate — zero binding side-effects)
        Item {
            id: leftColumn
            visible: !root.narrowMode
            x: 0
            width: wideStage.leftColWidth
            height: leftInner.implicitHeight
            anchors.verticalCenter: parent.verticalCenter

            Behavior on width { NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }

            transform: Translate {
                x: root.showLyricsColumn ? 0 : Math.round((wideStage.width - leftColumn.width) * 0.5)
                Behavior on x { NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
            }

            ColumnLayout {
                id: leftInner
                width: parent.width
                spacing: 18

                // Static High-Resolution Artwork (280ms track crossfade, subtle pause scale 0.94, NEVER rotates)
                Item {
                    id: wideCoverAnchor
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: wideStage.coverSize
                    Layout.preferredHeight: wideStage.coverSize
                    opacity: (root.isHeroFlightActive && !root.narrowMode) ? 0.0 : 1.0

                    Behavior on Layout.preferredWidth { NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
                    Behavior on Layout.preferredHeight { NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }

                    Item {
                        anchors.fill: parent
                        scale: appController.isPlaying ? 1.0 : 0.94
                        Behavior on scale { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }

                        CrossfadeCover {
                            anchors.fill: parent
                            sourceUrl: appController.playingCoverUrl
                            radius: 10
                            decodeSize: 768
                            fallbackIconSize: 64
                            shadowEnabled: true
                            shadowColor: "#A0000000"
                            shadowBlur: 0.9
                            shadowVerticalOffset: 18
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 10
                            color: "transparent"
                            border.width: 1
                            border.color: "#22FFFFFF"
                        }
                    }
                }

                // Track Identity + Love SVG
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    opacity: root.stageReveal
                    transform: Translate { y: (1.0 - root.stageReveal) * 22 }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Text {
                            Layout.fillWidth: true
                            text: appController.playingTrackTitle
                            color: "#FFFFFF"
                            font.pixelSize: 20
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: appController.playingTrackArtist + " — " + appController.playingAlbumTitle
                            color: "#B8B8C2"
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                    }

                    Rectangle {
                        width: 36
                        height: 36
                        radius: 18
                        color: loveHover.containsMouse ? "#24FFFFFF" : "#12FFFFFF"

                        SvgIcon {
                            anchors.centerIn: parent
                            name: appController.playingTrackLoved ? "heart-filled" : "heart-outline"
                            size: 17
                            color: appController.playingTrackLoved ? "#FA4B66" : "#DCE0E8"
                        }

                        MouseArea {
                            id: loveHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appController.toggleTrackLoved(appController.playingTrackId)
                        }
                    }
                }

                // Sleek Seek Bar + tnum timestamps
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    opacity: root.stageReveal
                    transform: Translate { y: (1.0 - root.stageReveal) * 26 }

                    Item {
                        id: overlaySeek
                        Layout.fillWidth: true
                        height: 18

                        property real ratio: {
                            if (appController.durationMs <= 0) return 0
                            var cur = root.draggingSeek ? root.dragSeekMs : appController.positionMs
                            return Math.max(0, Math.min(1, cur / appController.durationMs))
                        }

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: overlaySeekMouse.containsMouse || root.draggingSeek ? 6 : 4
                            radius: height / 2
                            color: "#26FFFFFF"
                            Behavior on height { NumberAnimation { duration: 120 } }

                            Rectangle {
                                width: parent.width * overlaySeek.ratio
                                height: parent.height
                                radius: parent.radius
                                color: "#F2FFFFFF"
                            }
                        }

                        MouseArea {
                            id: overlaySeekMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPressed: function(mouse) {
                                if (appController.durationMs <= 0) return
                                root.draggingSeek = true
                                root.dragSeekMs = Math.max(0, Math.min(1, mouse.x / width)) * appController.durationMs
                            }
                            onPositionChanged: function(mouse) {
                                if (!root.draggingSeek || appController.durationMs <= 0) return
                                root.dragSeekMs = Math.max(0, Math.min(1, mouse.x / width)) * appController.durationMs
                            }
                            onReleased: {
                                if (root.draggingSeek) {
                                    root.draggingSeek = false
                                    appController.seekMs(Math.round(root.dragSeekMs))
                                    root.requestPhysicsWake(0.9)
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: appController.formatTime(root.draggingSeek ? root.dragSeekMs : appController.positionMs)
                            color: "#A4A4AE"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: appController.formatTime(appController.durationMs)
                            color: "#A4A4AE"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }

                // Pure SVG Transport Controls
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 32
                    opacity: root.stageReveal
                    transform: Translate { y: (1.0 - root.stageReveal) * 28 }

                    Item {
                        width: 34; height: 34
                        opacity: (appController.canGoPrevious || appController.positionMs > 3000) ? 1.0 : 0.34
                        SvgIcon {
                            anchors.centerIn: parent
                            name: "prev"
                            size: 22
                            color: ovPrevMouse.containsMouse ? "#FFFFFF" : "#E0E0E6"
                        }
                        MouseArea {
                            id: ovPrevMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: appController.previousTrack()
                        }
                    }

                    Rectangle {
                        width: 52
                        height: 52
                        radius: 26
                        color: ovPlayMouse.containsMouse ? "#FFFFFF" : "#EEFFFFFF"
                        scale: ovPlayMouse.pressed ? 0.93 : 1.0
                        Behavior on scale { NumberAnimation { duration: 100 } }

                        SvgIcon {
                            anchors.centerIn: parent
                            anchors.horizontalCenterOffset: appController.isPlaying ? 0 : 2
                            name: appController.isPlaying ? "pause" : "play"
                            size: 22
                            color: "#141416"
                        }

                        MouseArea {
                            id: ovPlayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: appController.togglePlayPause()
                        }
                    }

                    Item {
                        width: 34; height: 34
                        opacity: appController.canGoNext ? 1.0 : 0.34
                        SvgIcon {
                            anchors.centerIn: parent
                            name: "next"
                            size: 22
                            color: ovNextMouse.containsMouse ? "#FFFFFF" : "#E0E0E6"
                        }
                        MouseArea {
                            id: ovNextMouse; anchors.fill: parent; hoverEnabled: true
                            enabled: appController.canGoNext
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: appController.nextTrack()
                        }
                    }
                }

                // Volume Row with SVG icon
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    opacity: root.stageReveal
                    transform: Translate { y: (1.0 - root.stageReveal) * 28 }

                    Item {
                        Layout.preferredWidth: 24; Layout.preferredHeight: 24
                        SvgIcon {
                            anchors.centerIn: parent
                            name: root.volumeIconName
                            size: 16
                            color: "#B4B4BC"
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: appController.toggleMute()
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        height: 18

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: ovVolMouse.containsMouse || ovVolMouse.pressed ? 5 : 3
                            radius: height / 2
                            color: "#24FFFFFF"
                            Behavior on height { NumberAnimation { duration: 120 } }

                            Rectangle {
                                width: parent.width * (appController.isMuted ? 0 : appController.volume)
                                height: parent.height
                                radius: parent.radius
                                color: "#D8FFFFFF"
                            }
                        }

                        MouseArea {
                            id: ovVolMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onPressed: function(mouse) { appController.volume = Math.max(0, Math.min(1, mouse.x / width)) }
                            onPositionChanged: function(mouse) { if (pressed) appController.volume = Math.max(0, Math.min(1, mouse.x / width)) }
                        }
                    }
                }

                // Quiet Instrumental / No-Lyrics notice
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    visible: !root.showLyricsColumn
                    spacing: 8

                    Text {
                        text: lyricModel.isLoading
                              ? "正在匹配歌词..."
                              : (lyricModel.isInstrumental ? "纯音乐 · 静心聆听" : "暂未找到歌词")
                        color: "#9E9EA8"
                        font.pixelSize: 12
                    }

                    Rectangle {
                        visible: !lyricModel.isLoading
                        height: 26; width: searchNoLyrRow.implicitWidth + 16; radius: 7
                        color: searchNoLyrMouse.containsMouse ? "#24FFFFFF" : "#14FFFFFF"
                        Row {
                            id: searchNoLyrRow; anchors.centerIn: parent; spacing: 5
                            SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 12; color: "#DCE0E8" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "搜索歌词"; color: "#DCE0E8"; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: searchNoLyrMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { root.toolsTab = 0; root.toolsOpen = true }
                        }
                    }

                    Rectangle {
                        visible: !lyricModel.isLoading
                        height: 26; width: impNoLyrTxt.implicitWidth + 16; radius: 7
                        color: impNoLyrMouse.containsMouse ? "#24FFFFFF" : "#14FFFFFF"
                        Text { id: impNoLyrTxt; anchors.centerIn: parent; text: "导入歌词"; color: "#DCE0E8"; font.pixelSize: 11 }
                        MouseArea {
                            id: impNoLyrMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: lyricFileDialog.open()
                        }
                    }
                }
            }
        }

        // Narrow Mode Instrumental / No-Lyrics Centered Cover
        ColumnLayout {
            id: narrowPureCol
            visible: root.narrowMode && !root.showLyricsColumn
            anchors.centerIn: parent
            spacing: 16

            readonly property real miniCenterCover: root._analyticMiniCenterCover

            Item {
                id: narrowCenterCoverAnchor
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: parent.miniCenterCover
                Layout.preferredHeight: parent.miniCenterCover
                opacity: (root.isHeroFlightActive && root.narrowMode && !root.showLyricsColumn) ? 0.0 : 1.0

                Item {
                    anchors.fill: parent
                    scale: appController.isPlaying ? 1.0 : 0.94
                    Behavior on scale { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }

                    CrossfadeCover {
                        anchors.fill: parent
                        sourceUrl: appController.playingCoverUrl
                        radius: 10
                        decodeSize: 512
                        fallbackIconSize: 52
                        shadowEnabled: true
                        shadowColor: "#90000000"
                        shadowBlur: 0.8
                        shadowVerticalOffset: 14
                    }
                }
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8
                Text {
                    text: lyricModel.isLoading ? "正在匹配歌词..." : (lyricModel.isInstrumental ? "纯音乐 · 静心聆听" : "暂未找到歌词")
                    color: "#9E9EA8"; font.pixelSize: 12
                }
                Rectangle {
                    visible: !lyricModel.isLoading
                    height: 26; width: nSearchTxt.implicitWidth + 16; radius: 7; color: "#18FFFFFF"
                    Text { id: nSearchTxt; anchors.centerIn: parent; text: "搜索"; color: "#E5E5EA"; font.pixelSize: 11 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.toolsTab = 0; root.toolsOpen = true } }
                }
                Rectangle {
                    visible: !lyricModel.isLoading
                    height: 26; width: nImpTxt.implicitWidth + 16; radius: 7; color: "#18FFFFFF"
                    Text { id: nImpTxt; anchors.centerIn: parent; text: "导入"; color: "#E5E5EA"; font.pixelSize: 11 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: lyricFileDialog.open() }
                }
            }
        }

        // =====================================================================
        // APPLE MUSIC V2 FLOWING LYRICS HALL
        // Directly visible ListView (ZERO visible:false FBO / MultiEffect trap!)
        // =====================================================================
        Item {
            id: lyricsColumn
            x: wideStage.fixedLyricsX
            y: 0
            width: wideStage.fixedLyricsWidth
            height: wideStage.height

            transform: Translate {
                y: (1.0 - root.stageReveal) * 32
            }

            opacity: (root.showLyricsColumn ? 1.0 : 0.0) * root.stageReveal
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            readonly property int lyricFontSize: root.narrowMode ? 22 : 29
            readonly property int transFontSize: root.narrowMode ? 14 : 16

            ListView {
                id: lyricList
                anchors.fill: parent
                visible: true
                clip: true
                model: lyricModel
                spacing: root.narrowMode ? 20 : 26
                topMargin: height * 0.36
                bottomMargin: height * 0.48
                cacheBuffer: 700
                boundsBehavior: Flickable.DragOverBounds

                preferredHighlightBegin: height * 0.36
                preferredHighlightEnd: height * 0.36
                highlightRangeMode: ListView.NoHighlightRange
                highlightMoveDuration: 520

                onMovementStarted: {
                    root._wheelScrollActive = false
                    root.engageUserScroll()
                }

                // Inertial smooth mouse-wheel scrolling (zero abrupt stepping, never fights drag)
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        root.engageUserScroll()
                        var minY = -lyricList.topMargin
                        var maxY = Math.max(minY, lyricList.contentHeight - lyricList.height + lyricList.bottomMargin)
                        var base = root._wheelScrollActive ? root._wheelTargetY : lyricList.contentY
                        var delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : (event.angleDelta.y * 0.85)
                        root._wheelTargetY = Math.max(minY, Math.min(maxY, base - delta))
                        root._wheelScrollActive = true
                        root.requestPhysicsWake(0.9)
                    }
                }

                delegate: Item {
                    id: lineDelegate
                    required property int index
                    required property var startMs
                    required property var endMs
                    required property string text
                    required property string translation
                    required property string romaji
                    required property bool isInterlude
                    required property bool hasWords
                    required property var words

                    readonly property bool isActive: lyricModel.isSynced
                                                     ? (index === lyricModel.activeLineIndex)
                                                     : true
                    readonly property bool isNextLine: lyricModel.isSynced && (index === lyricModel.activeLineIndex + 1)
                    readonly property int dist: lyricModel.isSynced
                                                ? Math.abs(index - lyricModel.activeLineIndex)
                                                : 0
                    // Unified line topology for nearby lines (dist <= 3) so switching lines NEVER
                    // destroys/recreates 60 Text nodes on one frame or causes line-wrap jumps!
                    readonly property bool useWordFlow: !isInterlude && hasWords && (!lyricModel.isSynced || dist <= 3)

                    readonly property real distanceOpacity: {
                        if (!lyricModel.isSynced) return 0.92
                        if (isActive) return 1.0
                        if (dist === 1) return 0.46
                        if (dist === 2) return 0.28
                        if (dist === 3) return 0.18
                        return 0.12
                    }
                    readonly property real distanceScale: {
                        if (!lyricModel.isSynced) return 1.0
                        if (isActive) return 1.0
                        if (dist === 1) return 0.974
                        if (dist === 2) return 0.956
                        return 0.942
                    }

                    // Smooth non-FBO top/bottom viewport edge fade (lyrics can NEVER vanish!)
                    readonly property real relCenterY: (y + height * 0.5) - lyricList.contentY
                    readonly property real edgeFade: {
                        var vh = lyricList.height
                        if (vh <= 1) return 1.0
                        var topFade = Math.max(0.0, Math.min(1.0, relCenterY / (vh * 0.14)))
                        var botFade = Math.max(0.0, Math.min(1.0, (vh - relCenterY) / (vh * 0.16)))
                        return Math.min(topFade, botFade)
                    }

                    // Whisper-subtle cascade wave (critically damped, max ±3.5px — felt as silk, never deliberate bounce)
                    property real cascadeY: 0.0
                    property real cascadeVel: 0.0
                    property int _appliedWaveId: 0

                    Connections {
                        target: root
                        enabled: root.opened && lineDelegate.dist <= 5
                        function onPhysicsTick(dt, clockSec) {
                            if (lineDelegate._appliedWaveId !== root.cascadeWaveId && root.cascadeWaveId > 0) {
                                var delay = Math.min(5, lineDelegate.dist) * 0.032
                                if (clockSec >= root.cascadeWaveTime + delay) {
                                    lineDelegate._appliedWaveId = root.cascadeWaveId
                                    var strength = (lineDelegate.dist === 0) ? 8.0 : (14.0 + Math.min(3, lineDelegate.dist) * 4.0)
                                    lineDelegate.cascadeVel += root.cascadeWaveDir * strength
                                }
                            }
                            if (Math.abs(lineDelegate.cascadeY) > 0.03 || Math.abs(lineDelegate.cascadeVel) > 0.06) {
                                var steps = dt > 0.017 ? 2 : 1
                                var h = dt / steps
                                for (var i = 0; i < steps; ++i) {
                                    var accel = -130.0 * lineDelegate.cascadeY - 23.0 * lineDelegate.cascadeVel
                                    lineDelegate.cascadeVel += accel * h
                                    lineDelegate.cascadeY += lineDelegate.cascadeVel * h
                                }
                                lineDelegate.cascadeY = Math.max(-3.5, Math.min(3.5, lineDelegate.cascadeY))
                            } else if (lineDelegate.cascadeY !== 0.0 || lineDelegate.cascadeVel !== 0.0) {
                                lineDelegate.cascadeY = 0.0
                                lineDelegate.cascadeVel = 0.0
                            }
                        }
                    }

                    width: lyricList.width - 8
                    height: lineInner.implicitHeight + 12

                    Item {
                        id: lineVisual
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        height: lineInner.implicitHeight
                        transformOrigin: Item.Left
                        scale: lineDelegate.distanceScale

                        // Whisper-subtle cascade vertical follow-through via Translate
                        transform: Translate {
                            y: lineDelegate.cascadeY
                        }

                        readonly property real baseVisualOpacity: lineHover.containsMouse && !lineDelegate.isActive
                                                                  ? Math.min(0.82, lineDelegate.distanceOpacity + 0.32)
                                                                  : lineDelegate.distanceOpacity
                        property real smoothBaseOpacity: baseVisualOpacity
                        Behavior on smoothBaseOpacity { NumberAnimation { duration: 420; easing.type: Easing.OutCubic } }

                        // Active line immediately hands opacity control to per-word #75FFFFFF (= 0.46)
                        // so transitioning from dist=1 (0.46) -> active NEVER dips dark!
                        opacity: (lineDelegate.isActive ? 1.0 : smoothBaseOpacity) * lineDelegate.edgeFade

                        Behavior on scale { NumberAnimation { duration: 460; easing.type: Easing.OutQuart } }

                        // Per-line optical depth-of-field Gaussian blur (dist <= 4, focuses immediately on hover/scroll)
                        readonly property real targetBlur: {
                            if (!root.blurPrefEnabled || root.userScrolling || lineHover.containsMouse) return 0.0
                            if (!lyricModel.isSynced || lineDelegate.isActive || lineDelegate.dist > 4) return 0.0
                            if (lineDelegate.dist === 1) return 0.14
                            if (lineDelegate.dist === 2) return 0.30
                            return 0.44
                        }
                        property real currentBlur: targetBlur
                        Behavior on currentBlur { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

                        // Only allocates a blur layer on visible inactive nearby lines when blur > 0.005 (never visible:false!)
                        layer.enabled: currentBlur > 0.005
                        layer.smooth: true
                        layer.effect: MultiEffect {
                            blurEnabled: true
                            blurMax: 28
                            blur: lineVisual.currentBlur
                        }

                        Column {
                            id: lineInner
                            width: parent.width
                            spacing: 5

                            // Romaji above main text (active & next line)
                            Text {
                                width: parent.width
                                visible: appController.showRomaji &&
                                         lineDelegate.romaji !== "" &&
                                         !lineDelegate.isInterlude &&
                                         (lineDelegate.isActive || lineDelegate.isNextLine)
                                text: lineDelegate.romaji
                                color: lineDelegate.isActive ? "#D4DCE8" : "#96A0B0"
                                font.pixelSize: root.narrowMode ? 11 : 13
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }

                            // Living Breathing Interlude Orbs (continuous sine wave + 0.85s anticipation contraction)
                            Item {
                                id: interludeRow
                                visible: lineDelegate.isInterlude
                                width: 120
                                height: 34

                                readonly property real remainSec: Math.max(0.0, (lineDelegate.endMs - lyricModel.currentPositionMs) / 1000.0)
                                readonly property real rawAntic: (lineDelegate.isActive && remainSec < 0.85)
                                                                 ? Math.max(0.0, Math.min(1.0, (0.85 - remainSec) / 0.85))
                                                                 : 0.0
                                readonly property real anticipation: rawAntic * rawAntic * (3.0 - 2.0 * rawAntic)
                                readonly property real orbStep: 22.0 * (1.0 - 0.48 * anticipation)

                                Repeater {
                                    model: 3
                                    Item {
                                        required property int index
                                        readonly property real wave: lineDelegate.isActive
                                                                     ? (0.5 + 0.5 * Math.sin(root.animClockSec * 2.6 - index * 0.95))
                                                                     : 0.22
                                        readonly property real antic: interludeRow.anticipation
                                        readonly property real centerOffset: (index - 1) * interludeRow.orbStep

                                        x: 28 + centerOffset - width * 0.5
                                        y: (parent.height - height) * 0.5
                                        width: 18
                                        height: 18

                                        // Soft outer luminous halo
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 18
                                            height: 18
                                            radius: 9
                                            color: "#FFFFFF"
                                            opacity: lineDelegate.isActive ? (0.20 * parent.wave * (1.0 - parent.antic * 0.8)) : 0.0
                                            scale: 0.95 + 0.45 * parent.wave
                                        }

                                        // Core breathing orb
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 10
                                            height: 10
                                            radius: 5
                                            color: "#FFFFFF"
                                            opacity: lineDelegate.isActive
                                                     ? ((0.38 + 0.62 * parent.wave) * (1.0 - 0.55 * parent.antic))
                                                     : 0.30
                                            scale: lineDelegate.isActive
                                                   ? ((0.80 + 0.32 * parent.wave) * (1.0 - 0.44 * parent.antic))
                                                   : 0.84
                                        }
                                    }
                                }
                            }

                            // Apple Music V2 Per-Character 2nd-Order Spring Physics + GLSL Liquid Feathered Sweep
                            Flow {
                                width: parent.width
                                visible: lineDelegate.useWordFlow
                                spacing: 0

                                Repeater {
                                    model: lineDelegate.useWordFlow ? lineDelegate.words : []

                                    Item {
                                        id: wordSlot
                                        required property var modelData

                                        readonly property real durMs: Math.max(70, modelData.endMs - modelData.startMs)
                                        readonly property real wordProg: {
                                            if (!lineDelegate.isActive) {
                                                return (lyricModel.isSynced && lineDelegate.index < lyricModel.activeLineIndex) ? 1.0 : 0.0
                                            }
                                            var pos = lyricModel.currentPositionMs
                                            var s = modelData.startMs
                                            var e = modelData.endMs
                                            if (pos <= s) return 0.0
                                            if (pos >= e || e <= s) return 1.0
                                            return (pos - s) / (e - s)
                                        }
                                        readonly property bool isSinging: lineDelegate.isActive && wordProg > 0.0 && wordProg < 1.0
                                        readonly property bool isLongNote: durMs >= 540
                                        readonly property bool isShortCjk: {
                                            var t = modelData.text.trim()
                                            return t.length > 0 && t.length <= 2 && t.charCodeAt(0) >= 0x2E80
                                        }
                                        readonly property real maxScaleDelta: isShortCjk ? 0.045 : 0.032

                                        // Whisper-subtle continuous lift & glow (barely noticeable breathing, zero deliberate jump)
                                        readonly property real targetLift: {
                                            if (!lineDelegate.isActive || wordProg <= 0.0) return 0.0
                                            if (wordProg >= 1.0) return 0.0
                                            var env = Math.sin(Math.min(1.0, wordProg) * Math.PI)
                                            return isLongNote ? Math.min(1.0, env * 1.08) : (env * 0.88)
                                        }
                                        readonly property real targetGlow: {
                                            if (!lineDelegate.isActive || wordProg <= 0.0) return 0.0
                                            if (wordProg >= 1.0) return 0.02
                                            var env = Math.sin(Math.min(1.0, wordProg) * Math.PI)
                                            var basePeak = isLongNote ? 0.56 : 0.38
                                            return basePeak * Math.sqrt(Math.max(0.0, env))
                                        }

                                        // Critically-damped silk spring (stiffness=170, damping=26 -> zeta≈1.0, zero bounce!)
                                        property real springLift: 0.0
                                        property real springLiftVel: 0.0
                                        property real springGlow: 0.0
                                        property real springGlowVel: 0.0

                                        readonly property bool needsSweepShader: lineDelegate.isActive &&
                                                                                 ((wordProg > 0.001 && wordProg < 0.999) || springGlow > 0.012)

                                        Connections {
                                            target: root
                                            enabled: root.opened && lineDelegate.dist <= 2
                                            function onPhysicsTick(dt) {
                                                var tl = wordSlot.targetLift
                                                var tg = wordSlot.targetGlow
                                                var dl = tl - wordSlot.springLift
                                                var dg = tg - wordSlot.springGlow
                                                if (Math.abs(dl) > 0.0006 || Math.abs(wordSlot.springLiftVel) > 0.0008 ||
                                                    Math.abs(dg) > 0.0006 || Math.abs(wordSlot.springGlowVel) > 0.0008) {
                                                    var steps = dt > 0.017 ? 2 : 1
                                                    var h = dt / steps
                                                    for (var i = 0; i < steps; ++i) {
                                                        var al = 170.0 * (tl - wordSlot.springLift) - 26.0 * wordSlot.springLiftVel
                                                        wordSlot.springLiftVel += al * h
                                                        wordSlot.springLift += wordSlot.springLiftVel * h

                                                        var ag = 160.0 * (tg - wordSlot.springGlow) - 25.0 * wordSlot.springGlowVel
                                                        wordSlot.springGlowVel += ag * h
                                                        wordSlot.springGlow += wordSlot.springGlowVel * h
                                                    }
                                                } else if (wordSlot.springLift !== tl || wordSlot.springGlow !== tg) {
                                                    wordSlot.springLift = tl
                                                    wordSlot.springLiftVel = 0.0
                                                    wordSlot.springGlow = tg
                                                    wordSlot.springGlowVel = 0.0
                                                }
                                            }
                                        }

                                        width: wordBase.implicitWidth
                                        height: wordBase.implicitHeight + 6
                                        z: isSinging ? 20 : (wordProg >= 1.0 ? 5 : 1)

                                        Item {
                                            id: glyphMotion
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            height: wordBase.implicitHeight
                                            transformOrigin: Item.Bottom
                                            scale: 1.0 + wordSlot.maxScaleDelta * Math.max(0.0, wordSlot.springLift)
                                            // Feather-light 1.4px float via Translate (felt, never jarring!)
                                            transform: Translate {
                                                y: -1.4 * Math.max(0.0, wordSlot.springLift)
                                            }

                                            // Padded glyph container so the 9-tap Gaussian bloom halo breathes freely without clipping
                                            Item {
                                                id: glyphLayer
                                                x: -6
                                                y: -6
                                                width: parent.width + 12
                                                height: parent.height + 12

                                                layer.enabled: root._wordSweepShaderReady && wordSlot.needsSweepShader
                                                layer.smooth: true
                                                layer.samplerName: "uSource"
                                                layer.effect: ShaderEffect {
                                                    property variant uSource
                                                    property real uProgress: wordSlot.wordProg
                                                    property real uGlowStrength: Math.max(0.0, wordSlot.springGlow)
                                                    property color uActiveColor: "#FFFFFF"
                                                    property color uBaseColor: "#75FFFFFF"
                                                    property vector2d uTexelSize: Qt.vector2d(1.0 / Math.max(1.0, glyphLayer.width),
                                                                                              1.0 / Math.max(1.0, glyphLayer.height))
                                                    fragmentShader: "qrc:/shaders/lyric_word_sweep.frag.qsb"
                                                }

                                                Text {
                                                    id: wordBase
                                                    anchors.centerIn: parent
                                                    text: wordSlot.modelData.text
                                                    // White mask when shader active or line inactive/done; #75FFFFFF (0.46) matches dist=1 seamlessly!
                                                    color: (glyphLayer.layer.enabled || !lineDelegate.isActive || wordSlot.wordProg >= 0.999)
                                                           ? "#FFFFFF"
                                                           : "#75FFFFFF"
                                                    font.pixelSize: lyricsColumn.lyricFontSize
                                                    font.weight: Font.Bold
                                                }
                                            }

                                            // Graceful fallback sweep ONLY when lyric_word_sweep.frag.qsb is unavailable
                                            Item {
                                                visible: !root._wordSweepShaderReady && lineDelegate.isActive &&
                                                         wordSlot.wordProg > 0.001 && wordSlot.wordProg < 0.999
                                                anchors.left: parent.left
                                                anchors.top: parent.top
                                                anchors.bottom: parent.bottom
                                                width: wordBase.implicitWidth * wordSlot.wordProg
                                                clip: true

                                                Text {
                                                    text: wordSlot.modelData.text
                                                    color: "#FFFFFF"
                                                    font.pixelSize: lyricsColumn.lyricFontSize
                                                    font.weight: Font.Bold
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Standard line text (for line-synced lyrics or far lines dist > 3)
                            Text {
                                width: parent.width
                                visible: !lineDelegate.isInterlude && !lineDelegate.useWordFlow
                                text: lineDelegate.text
                                color: "#FFFFFF"
                                font.pixelSize: lyricsColumn.lyricFontSize
                                font.weight: Font.Bold
                                wrapMode: Text.Wrap
                                lineHeight: 1.22
                            }

                            // Translation below main text
                            Text {
                                width: parent.width
                                visible: appController.showTranslation &&
                                         lineDelegate.translation !== "" &&
                                         !lineDelegate.isInterlude
                                text: lineDelegate.translation
                                color: lineDelegate.isActive ? "#D4FFFFFF" : "#A4FFFFFF"
                                font.pixelSize: lyricsColumn.transFontSize
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                                lineHeight: 1.26
                            }
                        }
                    }

                    MouseArea {
                        id: lineHover
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: lyricModel.isSynced && !lineDelegate.isInterlude
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            var target = lyricModel.seekTargetForLine(lineDelegate.index)
                            if (target >= 0) {
                                appController.seekMs(target)
                                root.resumeAutoFollow()
                                root.requestPhysicsWake(1.0)
                            }
                        }
                    }
                }
            }

            // Floating bottom-right conditional capsules
            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 6
                spacing: 6
                z: 4

                Rectangle {
                    visible: root.userScrolling && lyricModel.isSynced
                    height: 28
                    width: backCurTxt.implicitWidth + 20
                    radius: 14
                    color: backCurMouse.containsMouse ? "#38FFFFFF" : "#22FFFFFF"
                    border.width: 1
                    border.color: "#3CFFFFFF"

                    Text {
                        id: backCurTxt
                        anchors.centerIn: parent
                        text: "回到当前"
                        color: "#FFFFFF"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: backCurMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.resumeAutoFollow()
                    }
                }

                Rectangle {
                    visible: !root.narrowMode && lyricModel.hasTranslation
                    width: 30; height: 28; radius: 14
                    color: appController.showTranslation ? "#34FFFFFF" : "#16FFFFFF"
                    border.width: 1
                    border.color: appController.showTranslation ? "#50FFFFFF" : "#22FFFFFF"

                    Text {
                        anchors.centerIn: parent
                        text: "译"
                        color: appController.showTranslation ? "#FFFFFF" : "#9A9AA4"
                        font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: appController.showTranslation = !appController.showTranslation
                    }
                }

                Rectangle {
                    visible: !root.narrowMode && lyricModel.hasRomaji
                    width: 30; height: 28; radius: 14
                    color: appController.showRomaji ? "#34FFFFFF" : "#16FFFFFF"
                    border.width: 1
                    border.color: appController.showRomaji ? "#50FFFFFF" : "#22FFFFFF"

                    Text {
                        anchors.centerIn: parent
                        text: "音"
                        color: appController.showRomaji ? "#FFFFFF" : "#9A9AA4"
                        font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: appController.showRomaji = !appController.showRomaji
                    }
                }
            }
        }
    }

    // =========================================================================
    // NARROW MODE BOTTOM INTEGRATED TRANSPORT BAR (width < 760)
    // =========================================================================
    Item {
        id: narrowFooter
        visible: root.narrowMode
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 92
        z: 10
        opacity: root.chromeReveal
        transform: Translate { y: (1.0 - root.chromeReveal) * 24 }

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: "#16FFFFFF"
        }

        Item {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 56

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Rectangle {
                    width: 30; height: 30; radius: 8
                    color: nLoveMouse.containsMouse ? "#20FFFFFF" : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: appController.playingTrackLoved ? "heart-filled" : "heart-outline"
                        size: 16
                        color: appController.playingTrackLoved ? "#FA4B66" : "#C4C4CC"
                    }
                    MouseArea {
                        id: nLoveMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: appController.toggleTrackLoved(appController.playingTrackId)
                    }
                }

                Rectangle {
                    width: 30; height: 30; radius: 8
                    color: appController.desktopLyricEnabled ? "#28FFFFFF" : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "desktop-lyrics"
                        size: 16
                        color: appController.desktopLyricEnabled ? "#FFFFFF" : "#A4A4AE"
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: appController.desktopLyricEnabled = !appController.desktopLyricEnabled
                    }
                }
            }

            Row {
                anchors.centerIn: parent
                spacing: 22

                Item {
                    width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter
                    opacity: (appController.canGoPrevious || appController.positionMs > 3000) ? 1.0 : 0.34
                    SvgIcon { anchors.centerIn: parent; name: "prev"; size: 19; color: "#F2F2F7" }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appController.previousTrack() }
                }

                Rectangle {
                    width: 40; height: 40; radius: 20; anchors.verticalCenter: parent.verticalCenter
                    color: "#F2FFFFFF"
                    SvgIcon {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: appController.isPlaying ? 0 : 1
                        name: appController.isPlaying ? "pause" : "play"
                        size: 18
                        color: "#141416"
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appController.togglePlayPause() }
                }

                Item {
                    width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter
                    opacity: appController.canGoNext ? 1.0 : 0.34
                    SvgIcon { anchors.centerIn: parent; name: "next"; size: 19; color: "#F2F2F7" }
                    MouseArea {
                        anchors.fill: parent; enabled: appController.canGoNext
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: appController.nextTrack()
                    }
                }
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Rectangle {
                    visible: lyricModel.hasTranslation
                    width: 28; height: 28; radius: 8
                    color: appController.showTranslation ? "#2EFFFFFF" : "transparent"
                    Text { anchors.centerIn: parent; text: "译"; color: appController.showTranslation ? "#FFFFFF" : "#A4A4AE"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appController.showTranslation = !appController.showTranslation }
                }

                Rectangle {
                    visible: lyricModel.hasRomaji
                    width: 28; height: 28; radius: 8
                    color: appController.showRomaji ? "#2EFFFFFF" : "transparent"
                    Text { anchors.centerIn: parent; text: "音"; color: appController.showRomaji ? "#FFFFFF" : "#A4A4AE"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appController.showRomaji = !appController.showRomaji }
                }

                Rectangle {
                    width: 30; height: 30; radius: 8
                    color: narrowVolPop.visible ? "#28FFFFFF" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: root.volumeIconName; size: 16; color: "#D4D4DC" }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: narrowVolPop.visible ? narrowVolPop.close() : narrowVolPop.open()
                    }

                    Popup {
                        id: narrowVolPop
                        x: -116
                        y: -48
                        width: 146
                        height: 38
                        padding: 0
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                        background: Rectangle {
                            radius: 10; color: "#F21C1C20"; border.width: 1; border.color: "#28FFFFFF"
                        }
                        contentItem: RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 12; spacing: 8
                            Item {
                                Layout.preferredWidth: 22; Layout.preferredHeight: 22
                                SvgIcon { anchors.centerIn: parent; name: root.volumeIconName; size: 15; color: "#D6D6DC" }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appController.toggleMute() }
                            }
                            Item {
                                Layout.fillWidth: true; height: 18
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: "#28FFFFFF"
                                    Rectangle { width: parent.width * (appController.isMuted ? 0 : appController.volume); height: parent.height; radius: 2; color: "#FFFFFF" }
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onPressed: function(m) { appController.volume = Math.max(0, Math.min(1, m.x / width)) }
                                    onPositionChanged: function(m) { if (pressed) appController.volume = Math.max(0, Math.min(1, m.x / width)) }
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 6
            anchors.leftMargin: Math.round(root.width * 0.10)
            anchors.rightMargin: Math.round(root.width * 0.10)
            height: 28

            RowLayout {
                anchors.fill: parent
                spacing: 8

                Text {
                    Layout.preferredWidth: 36
                    horizontalAlignment: Text.AlignRight
                    text: appController.formatTime(root.draggingSeek ? root.dragSeekMs : appController.positionMs)
                    color: "#A4A4AE"
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                }

                Item {
                    Layout.fillWidth: true
                    height: 18

                    property real ratio: {
                        if (appController.durationMs <= 0) return 0
                        var cur = root.draggingSeek ? root.dragSeekMs : appController.positionMs
                        return Math.max(0, Math.min(1, cur / appController.durationMs))
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: nSeekMouse.containsMouse || root.draggingSeek ? 5 : 3
                        radius: height / 2
                        color: "#28FFFFFF"
                        Behavior on height { NumberAnimation { duration: 120 } }

                        Rectangle {
                            width: parent.width * parent.parent.ratio
                            height: parent.height
                            radius: parent.radius
                            color: "#F2FFFFFF"
                        }
                    }

                    MouseArea {
                        id: nSeekMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(mouse) {
                            if (appController.durationMs <= 0) return
                            root.draggingSeek = true
                            root.dragSeekMs = Math.max(0, Math.min(1, mouse.x / width)) * appController.durationMs
                        }
                        onPositionChanged: function(mouse) {
                            if (!root.draggingSeek || appController.durationMs <= 0) return
                            root.dragSeekMs = Math.max(0, Math.min(1, mouse.x / width)) * appController.durationMs
                        }
                        onReleased: {
                            if (root.draggingSeek) {
                                root.draggingSeek = false
                                appController.seekMs(Math.round(root.dragSeekMs))
                                root.requestPhysicsWake(0.9)
                            }
                        }
                    }
                }

                Text {
                    Layout.preferredWidth: 36
                    text: appController.formatTime(appController.durationMs)
                    color: "#A4A4AE"
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                }
            }
        }
    }

    // =========================================================================
    // WIDE MODE AUTO-FADING TOP BAR (with frameless window drag & controls)
    // =========================================================================
    Item {
        id: wideTopBar
        visible: !root.narrowMode
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 54
        opacity: (root.topBarVisible ? 1.0 : 0.0) * root.chromeReveal
        Behavior on opacity { NumberAnimation { duration: 240; easing.type: Easing.InOutQuad } }
        z: 30

        HoverHandler { id: wideTopHover }

        MouseArea {
            anchors.fill: parent
            onPressed: { if (root.hostWindow) root.hostWindow.startSystemMove() }
            onDoubleClicked: root.toggleHostMaximize()
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 12
            spacing: 10

            CreamButton {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 11
                iconName: "chevron-down"
                label: "收起歌词"
                iconSize: 17
                groupState: overlayCreamGroup
                onClicked: root.closeRequested()
            }

            Text {
                text: appController.playingAlbumTitle
                color: "#D6D6DC"
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }

            Text {
                visible: appController.playingQualityBadge !== ""
                text: "·  " + appController.playingQualityBadge
                color: "#8E8E98"
                font.pixelSize: 11
            }

            Item { Layout.fillWidth: true }

            Row {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 11
                spacing: 6
                z: 20

                CreamButton {
                    visible: appController.playingBookletCount > 0
                    iconName: "booklet"
                    label: "内页 · " + appController.playingBookletCount + " 页"
                    iconSize: 15
                    groupState: overlayCreamGroup
                    onClicked: root.openBookletRequested()
                }

                CreamButton {
                    iconName: "desktop-lyrics"
                    label: "桌面歌词"
                    iconSize: 15
                    active: appController.desktopLyricEnabled
                    hasBadgeDot: appController.desktopLyricEnabled
                    badgeColor: "#8CC4FF"
                    groupState: overlayCreamGroup
                    onClicked: appController.desktopLyricEnabled = !appController.desktopLyricEnabled
                }

                CreamButton {
                    iconName: "tune"
                    label: "歌词工具"
                    iconSize: 15
                    active: root.toolsOpen
                    hasBadgeDot: lyricModel.offsetMs !== 0
                    badgeColor: "#8CC4FF"
                    groupState: overlayCreamGroup
                    onClicked: root.toolsOpen = !root.toolsOpen
                }
            }

            Rectangle { width: 1; height: 16; color: "#20FFFFFF" }

            Row {
                spacing: 2

                Rectangle {
                    width: 32; height: 30; radius: 7
                    color: ovMinM.containsMouse ? "#20FFFFFF" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-min"; size: 14; color: "#D6D6DC" }
                    MouseArea { id: ovMinM; anchors.fill: parent; hoverEnabled: true; onClicked: { if (root.hostWindow) root.hostWindow.showMinimized() } }
                }

                Rectangle {
                    width: 32; height: 30; radius: 7
                    color: ovMaxM.containsMouse ? "#20FFFFFF" : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: (root.hostWindow && root.hostWindow.visibility === Window.Maximized) ? "win-restore" : "win-max"
                        size: 13
                        color: "#D6D6DC"
                    }
                    MouseArea { id: ovMaxM; anchors.fill: parent; hoverEnabled: true; onClicked: root.toggleHostMaximize() }
                }

                Rectangle {
                    width: 32; height: 30; radius: 7
                    color: ovClsM.containsMouse ? "#D93848" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 13; color: "#E5E5EA" }
                    MouseArea { id: ovClsM; anchors.fill: parent; hoverEnabled: true; onClicked: { if (root.hostWindow) root.hostWindow.close() } }
                }
            }
        }
    }

    // Click-outside dismissal backdrop when lyric drawer is open
    MouseArea {
        anchors.fill: parent
        visible: root.toolsOpen
        z: 40
        onClicked: root.toolsOpen = false
    }

    // =========================================================================
    // IN-APP MANUAL LYRIC SEARCH & SWITCHER + PREFERENCES DRAWER
    // =========================================================================
    Rectangle {
        id: toolsPopover
        anchors.top: parent.top
        anchors.topMargin: root.narrowMode ? 64 : 56
        anchors.right: parent.right
        anchors.rightMargin: root.narrowMode ? 14 : 24
        width: Math.min(360, parent.width - 28)
        height: root.toolsTab === 0
                ? Math.min(440, Math.max(270, root.height - 110))
                : Math.min(360, toolsPrefsCol.implicitHeight + 76)
        radius: 14
        color: "#F416171C"
        border.width: 1
        border.color: "#2CFFFFFF"
        visible: opacity > 0.01
        opacity: root.toolsOpen ? 1.0 : 0.0
        z: 45

        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

        transform: Translate {
            y: root.toolsOpen ? 0 : -8
            Behavior on y { NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }
        }

        // Prevent clicks inside popover from reaching dismiss MouseArea
        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            // Top 2-Tab Segmented Switcher
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 9
                color: "#14FFFFFF"
                border.width: 1
                border.color: "#16FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 3
                    spacing: 4

                    Repeater {
                        model: [
                            { title: "搜索与切换歌词", tab: 0 },
                            { title: "调校与偏好", tab: 1 }
                        ]

                        Rectangle {
                            required property var modelData
                            readonly property bool selected: root.toolsTab === modelData.tab
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 7
                            color: selected ? "#2EFFFFFF" : (tabM.containsMouse ? "#14FFFFFF" : "transparent")
                            border.width: selected ? 1 : 0
                            border.color: "#38FFFFFF"

                            Text {
                                anchors.centerIn: parent
                                text: modelData.title
                                color: selected ? "#FFFFFF" : "#A8A8B4"
                                font.pixelSize: 12
                                font.weight: selected ? Font.DemiBold : Font.Medium
                            }

                            MouseArea {
                                id: tabM
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.toolsTab = modelData.tab
                                    if (modelData.tab === 0 && lyricSearchInput.text.trim() === "") {
                                        root.prefillSearchQuery()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // =================================================================
            // TAB 0: 搜索与切换歌词 (Online Search + Candidate Switcher)
            // =================================================================
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: root.toolsTab === 0
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        Layout.fillWidth: true
                        height: 34
                        radius: 8
                        color: "#18FFFFFF"
                        border.width: 1
                        border.color: lyricSearchInput.activeFocus ? "#58FFFFFF" : "#22FFFFFF"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 8
                            spacing: 6

                            SvgIcon {
                                Layout.preferredWidth: 14
                                Layout.preferredHeight: 14
                                name: "search"
                                size: 14
                                color: "#9C9CA8"
                            }

                            TextField {
                                id: lyricSearchInput
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                placeholderText: "输入歌名、歌手搜索在线歌词..."
                                placeholderTextColor: "#787886"
                                color: "#FFFFFF"
                                font.pixelSize: 12
                                background: Item {}
                                leftPadding: 0
                                rightPadding: 0
                                topPadding: 0
                                bottomPadding: 0
                                verticalAlignment: TextInput.AlignVCenter
                                selectByMouse: true
                                onAccepted: {
                                    var q = text.trim()
                                    if (q.length > 0 && appController.searchLyricsOnline) {
                                        appController.searchLyricsOnline(q)
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 56
                        height: 34
                        radius: 8
                        color: doSearchMouse.containsMouse ? "#38FFFFFF" : "#24FFFFFF"
                        border.width: 1
                        border.color: "#32FFFFFF"

                        Text {
                            anchors.centerIn: parent
                            text: "搜索"
                            color: "#FFFFFF"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: doSearchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                var q = lyricSearchInput.text.trim()
                                if (q.length > 0 && appController.searchLyricsOnline) {
                                    appController.searchLyricsOnline(q)
                                }
                            }
                        }
                    }
                }

                // Current source & search status strip
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        text: "当前来源：" + (lyricModel.sourceLabel !== "" ? lyricModel.sourceLabel : "无")
                        color: "#9898A6"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: Boolean(lyricModel.isSearching) || lyricModel.isLoading
                        text: "搜索中..."
                        color: "#8CC4FF"
                        font.pixelSize: 11
                    }
                }

                // Candidate Results ListView
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    readonly property var candidates: lyricModel.candidateResults ? lyricModel.candidateResults : []

                    ListView {
                        id: candidateList
                        anchors.fill: parent
                        clip: true
                        spacing: 6
                        model: parent.candidates
                        boundsBehavior: Flickable.StopAtBounds

                        delegate: Rectangle {
                            id: candCard
                            required property int index
                            required property var modelData

                            readonly property string providerLabel: modelData.providerLabel
                                                                    ? String(modelData.providerLabel)
                                                                    : (modelData.provider ? String(modelData.provider) : "在线")
                            readonly property bool wordByWord: Boolean(modelData.isWordByWord || modelData.wordByWord)
                            readonly property bool hasTrans: Boolean(modelData.hasTranslation)
                            readonly property bool hasRom: Boolean(modelData.hasRomaji)
                            readonly property string albumStr: modelData.album ? String(modelData.album) : ""
                            readonly property string durDiff: modelData.durationDiffText ? String(modelData.durationDiffText) : ""

                            width: candidateList.width
                            height: candInner.implicitHeight + 16
                            radius: 9
                            color: candMouse.containsMouse ? "#24FFFFFF" : "#12FFFFFF"
                            border.width: 1
                            border.color: candMouse.containsMouse ? "#3CFFFFFF" : "#18FFFFFF"

                            ColumnLayout {
                                id: candInner
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Text {
                                        Layout.fillWidth: true
                                        text: (modelData.title ? String(modelData.title) : appController.playingTrackTitle) +
                                              (modelData.artist ? (" — " + String(modelData.artist)) : "")
                                        color: "#F5F5FA"
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        visible: candCard.durDiff !== ""
                                        text: candCard.durDiff
                                        color: "#9AD2A5"
                                        font.pixelSize: 10
                                        font.features: ({ "tnum": 1 })
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5

                                    // Provider badge
                                    Rectangle {
                                        height: 18
                                        width: provTxt.implicitWidth + 10
                                        radius: 4
                                        color: "#22FFFFFF"
                                        Text {
                                            id: provTxt
                                            anchors.centerIn: parent
                                            text: candCard.providerLabel
                                            color: "#D8DCE6"
                                            font.pixelSize: 10
                                            font.weight: Font.Medium
                                        }
                                    }

                                    // Word-by-word / Line-by-line badge
                                    Rectangle {
                                        height: 18
                                        width: wbwTxt.implicitWidth + 10
                                        radius: 4
                                        color: candCard.wordByWord ? "#365AA8FF" : "#18FFFFFF"
                                        border.width: candCard.wordByWord ? 1 : 0
                                        border.color: "#558CC4FF"
                                        Text {
                                            id: wbwTxt
                                            anchors.centerIn: parent
                                            text: candCard.wordByWord ? "逐字" : "逐行"
                                            color: candCard.wordByWord ? "#B8DCFF" : "#B4B4C0"
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }
                                    }

                                    // Translation badge
                                    Rectangle {
                                        visible: candCard.hasTrans
                                        height: 18
                                        width: 18
                                        radius: 4
                                        color: "#28FFFFFF"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "译"
                                            color: "#E8ECF4"
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }
                                    }

                                    // Romaji badge
                                    Rectangle {
                                        visible: candCard.hasRom
                                        height: 18
                                        width: 18
                                        radius: 4
                                        color: "#28FFFFFF"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "音"
                                            color: "#E8ECF4"
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }
                                    }

                                    Text {
                                        visible: candCard.albumStr !== ""
                                        Layout.fillWidth: true
                                        text: candCard.albumStr
                                        color: "#8E8E9B"
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            MouseArea {
                                id: candMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (appController.selectLyricCandidate) {
                                        appController.selectLyricCandidate(candCard.index)
                                    }
                                }
                            }
                        }
                    }

                    // Empty hint when no candidates yet
                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        visible: parent.candidates.length === 0 && !Boolean(lyricModel.isSearching)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: "输入关键词点击「搜索」获取多源在线歌词\n点击任意候选即可即时切换并自动保存"
                        color: "#7E7E8C"
                        font.pixelSize: 11
                        lineHeight: 1.45
                    }
                }
            }

            // =================================================================
            // TAB 1: 调校与偏好 (Offset, DOF Blur, Chinese Mode, Import/Export)
            // =================================================================
            ColumnLayout {
                id: toolsPrefsCol
                Layout.fillWidth: true
                visible: root.toolsTab === 1
                spacing: 11

                // Time Offset section
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "时间轴偏移"; color: "#E5E5EA"; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Item { Layout.fillWidth: true }
                        Text { text: lyricModel.sourceLabel; color: "#8E8E98"; font.pixelSize: 11 }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        Repeater {
                            model: [
                                { label: "-0.5s", delta: -500 },
                                { label: "-0.1s", delta: -100 },
                                { label: "重置", delta: 0 },
                                { label: "+0.1s", delta: 100 },
                                { label: "+0.5s", delta: 500 }
                            ]

                            Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                height: 28
                                radius: 6
                                color: offBtnMouse.containsMouse ? "#2AFFFFFF" : "#14FFFFFF"

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.delta === 0
                                          ? (lyricModel.offsetMs === 0 ? "0.0s" : ((lyricModel.offsetMs > 0 ? "+" : "") + (lyricModel.offsetMs / 1000.0).toFixed(1) + "s"))
                                          : modelData.label
                                    color: "#F2F2F7"
                                    font.pixelSize: 11
                                    font.features: ({ "tnum": 1 })
                                }

                                MouseArea {
                                    id: offBtnMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.delta === 0) appController.resetLyricOffset()
                                        else appController.adjustLyricOffset(modelData.delta)
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: "#18FFFFFF" }

                // Depth-of-Field Blur Toggle
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text { text: "景深模糊"; color: "#E5E5EA"; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Text { text: "非当前歌词行自动呈现光学虚化"; color: "#888894"; font.pixelSize: 10 }
                    }

                    Rectangle {
                        width: 40
                        height: 22
                        radius: 11
                        color: root.blurPrefEnabled ? "#5A9CF8" : "#28FFFFFF"
                        Behavior on color { ColorAnimation { duration: 160 } }

                        Rectangle {
                            width: 18
                            height: 18
                            radius: 9
                            y: 2
                            x: root.blurPrefEnabled ? 20 : 2
                            color: "#FFFFFF"
                            Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (appController.lyricBlurEnabled !== undefined) {
                                    appController.lyricBlurEnabled = !root.blurPrefEnabled
                                }
                            }
                        }
                    }
                }

                // Simplified / Traditional Chinese 3-way Pill
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text { text: "繁简显示"; color: "#E5E5EA"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        width: 168
                        height: 28
                        radius: 7
                        color: "#14FFFFFF"
                        border.width: 1
                        border.color: "#1CFFFFFF"

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 2
                            spacing: 2

                            Repeater {
                                model: [
                                    { label: "原版", key: "original" },
                                    { label: "简体", key: "simplified" },
                                    { label: "繁体", key: "traditional" }
                                ]

                                Rectangle {
                                    required property var modelData
                                    readonly property bool activeMode: root.currentChineseModeKey() === modelData.key
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: 5
                                    color: activeMode ? "#30FFFFFF" : (cmMouse.containsMouse ? "#16FFFFFF" : "transparent")

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: activeMode ? "#FFFFFF" : "#A4A4B0"
                                        font.pixelSize: 11
                                        font.weight: activeMode ? Font.DemiBold : Font.Medium
                                    }

                                    MouseArea {
                                        id: cmMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.setChineseModeKey(modelData.key)
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: "#18FFFFFF" }

                // Refetch / Import / Export action row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        Layout.fillWidth: true; height: 32; radius: 7
                        color: refetchBtnMouse.containsMouse ? "#28FFFFFF" : "#14FFFFFF"
                        Row {
                            anchors.centerIn: parent; spacing: 4
                            SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "refresh"; size: 12; color: "#F2F2F7" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "重新匹配"; color: "#F2F2F7"; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: refetchBtnMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { root.toolsOpen = false; appController.refetchLyrics() }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; height: 32; radius: 7
                        color: importLrcMouse.containsMouse ? "#28FFFFFF" : "#14FFFFFF"
                        Row {
                            anchors.centerIn: parent; spacing: 4
                            SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "folder-plus"; size: 12; color: "#F2F2F7" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "导入本地"; color: "#F2F2F7"; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: importLrcMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { root.toolsOpen = false; lyricFileDialog.open() }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; height: 32; radius: 7
                        opacity: lyricModel.hasLyrics ? 1.0 : 0.42
                        color: (exportLrcMouse.containsMouse && lyricModel.hasLyrics) ? "#28FFFFFF" : "#14FFFFFF"
                        Row {
                            anchors.centerIn: parent; spacing: 4
                            SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "lyrics"; size: 12; color: "#F2F2F7" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "导出到目录"; color: "#F2F2F7"; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: exportLrcMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: lyricModel.hasLyrics
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (appController.exportCurrentLyrics) {
                                    appController.exportCurrentLyrics()
                                }
                                root.toolsOpen = false
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // SHARED-ELEMENT HERO COVER FLYER (Analytic target, zero frame-1 jump)
    // =========================================================================
    Item {
        id: heroCoverFlyer
        z: 80
        visible: root.isHeroFlightActive
        readonly property real t: root.openProgress
        readonly property real liftArc: Math.sin(t * Math.PI)
        readonly property real curSize: root.heroOriginSize + (root.targetCoverSize - root.heroOriginSize) * t
        readonly property real curRadius: 6.0 + (root.targetCoverRadius - 6.0) * t
        x: root.heroOriginX + (root.targetCoverX - root.heroOriginX) * t
        y: root.heroOriginY + (root.targetCoverY - root.heroOriginY) * t - liftArc * 16.0
        width: curSize
        height: curSize
        scale: appController.isPlaying ? (1.0 + liftArc * 0.03) : (1.0 - 0.06 * t)

        RoundedCoverArt {
            anchors.fill: parent
            sourceUrl: appController.playingCoverUrl
            radius: heroCoverFlyer.curRadius
            fallbackColor: "#2C2C2E"
            fallbackIcon: "music-note"
            fallbackIconSize: Math.round(20 + 44 * heroCoverFlyer.t)
            fallbackIconColor: "#58FFFFFF"
            decodeSize: 768
            shadowEnabled: true
            shadowColor: "#A0000000"
            shadowBlur: 0.35 + 0.55 * heroCoverFlyer.t
            shadowVerticalOffset: 4 + 14 * heroCoverFlyer.t
        }

        Rectangle {
            anchors.fill: parent
            radius: heroCoverFlyer.curRadius
            color: "transparent"
            border.width: 1
            border.color: "#22FFFFFF"
        }
    }
}
