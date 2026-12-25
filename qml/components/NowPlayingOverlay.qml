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

    // Continuous 0..1 Hero Spatial Expansion progress (0 = tucked in PlayerBar mini cover, 1 = full listening hall)
    property real openProgress: opened ? 1.0 : 0.0
    Behavior on openProgress {
        NumberAnimation {
            duration: root.opened ? 480 : 350
            easing.type: root.opened ? Easing.OutQuint : Easing.InOutCubic
        }
    }

    readonly property bool isHeroFlightActive: hasHeroOrigin && openProgress > 0.005 && openProgress < 0.992
    readonly property real backdropReveal: Math.min(1.0, openProgress * 1.48)
    readonly property real stageReveal: Math.max(0.0, Math.min(1.0, (openProgress - 0.36) / 0.64))
    readonly property real chromeReveal: Math.max(0.0, Math.min(1.0, (openProgress - 0.42) / 0.58))

    // Destination cover geometry in NowPlayingOverlay coordinates for seamless Shared-Element Hero flight
    property real targetCoverX: 80
    property real targetCoverY: 140
    property real targetCoverSize: 320
    property real targetCoverRadius: 10

    function syncTargetCoverGeometry() {
        var anchor = null
        var destRadius = 10
        var destSize = wideStage.coverSize
        if (root.narrowMode) {
            if (root.showLyricsColumn) {
                anchor = narrowTopCoverAnchor
                destSize = 44
                destRadius = 6
            } else {
                anchor = narrowCenterCoverAnchor
                destSize = narrowPureCol.miniCenterCover
                destRadius = 10
            }
        } else {
            anchor = wideCoverAnchor
            destSize = wideStage.coverSize
            destRadius = 10
        }
        if (anchor && anchor.width > 0) {
            var pt = anchor.mapToItem(root, 0, 0)
            targetCoverX = pt.x
            targetCoverY = pt.y
            targetCoverSize = destSize
            targetCoverRadius = destRadius
        }
    }

    property bool userScrolling: false
    property bool topBarVisible: true
    property bool toolsOpen: false
    property bool draggingSeek: false
    property real dragSeekMs: 0

    readonly property bool narrowMode: width < 760
    readonly property bool showLyricsColumn: lyricModel.hasLyrics && !lyricModel.isInstrumental
    readonly property string volumeIconName: (appController.isMuted || appController.volume <= 0.01)
                                             ? "volume-mute"
                                             : (appController.volume < 0.5 ? "volume-low" : "volume-high")

    QtObject {
        id: overlayCreamGroup
        property var meltedButton: null
    }

    visible: opened || openProgress > 0.005
    enabled: opened

    onOpenedChanged: {
        syncTargetCoverGeometry()
        if (opened) {
            userScrolling = false
            toolsOpen = false
            wakeTopBar()
            appController.syncLyricClock()
            Qt.callLater(function() {
                syncTargetCoverGeometry()
                scrollToActiveLine()
            })
        } else {
            toolsOpen = false
        }
    }

    onWidthChanged: if (visible) Qt.callLater(syncTargetCoverGeometry)
    onHeightChanged: if (visible) Qt.callLater(syncTargetCoverGeometry)

    function wakeTopBar() {
        topBarVisible = true
        idleTopTimer.restart()
    }

    function scrollToActiveLine() {
        if (!lyricModel.isSynced || lyricModel.activeLineIndex < 0) return
        lyricList.currentIndex = lyricModel.activeLineIndex
    }

    function engageUserScroll() {
        if (!lyricModel.isSynced) return
        userScrolling = true
        resumeFollowTimer.restart()
    }

    function resumeAutoFollow() {
        resumeFollowTimer.stop()
        userScrolling = false
        scrollToActiveLine()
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
        target: lyricModel
        function onActiveLineChanged() {
            if (root.opened && !root.userScrolling && lyricModel.isSynced && lyricModel.activeLineIndex >= 0) {
                lyricList.currentIndex = lyricModel.activeLineIndex
            }
        }
        function onDocumentChanged() {
            root.userScrolling = false
            resumeFollowTimer.stop()
            Qt.callLater(root.scrollToActiveLine)
        }
    }

    // VSync 60 fps word-level sweep clock (active ONLY while overlay is open & playing)
    FrameAnimation {
        running: root.opened && appController.isPlaying
        onTriggered: appController.syncLyricClock()
    }

    FileDialog {
        id: lyricFileDialog
        title: "导入本地歌词文件"
        nameFilters: ["歌词文件 (*.ttml *.yrc *.elrc *.lrc *.txt)", "所有文件 (*)"]
        onAccepted: appController.importLyricFile(selectedFile)
    }

    // Calm, low-saturation Apple Music-grade Fluid Backdrop blooming outward behind the expanding cover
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
            intensity: 0.92
        }

        Rectangle {
            anchors.fill: parent
            color: "#380D0E12"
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

        // Drag to move frameless window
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

            // 44x44 Static mini cover
            Item {
                id: narrowTopCoverAnchor
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                opacity: (root.isHeroFlightActive && root.narrowMode && root.showLyricsColumn) ? 0.0 : 1.0

                RoundedCoverArt {
                    anchors.fill: parent
                    sourceUrl: appController.playingCoverUrl
                    radius: 6
                    fallbackColor: "#2C2C2E"
                    fallbackIcon: "music-note"
                    fallbackIconSize: 20
                    fallbackIconColor: "#58FFFFFF"
                    decodeSize: 96
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "transparent"
                    border.width: 1
                    border.color: "#22FFFFFF"
                }
            }

            // Centered track title + artist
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

            // Compact CreamButton actions: Booklet / Lyric tools / Collapse / Window close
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
    // WIDE MODE LEFT COLUMN (width >= 760) & NARROW PURE-MUSIC CENTER COVER
    // =========================================================================
    Item {
        id: wideStage
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: root.narrowMode ? 62 : 62
        anchors.bottomMargin: root.narrowMode ? 94 : 32
        anchors.leftMargin: root.narrowMode ? 20 : Math.max(36, parent.width * 0.055)
        anchors.rightMargin: root.narrowMode ? 20 : Math.max(36, parent.width * 0.055)

        readonly property real leftColWidth: root.showLyricsColumn
                                             ? Math.min(390, Math.max(280, width * 0.35))
                                             : Math.min(420, Math.max(300, width * 0.40))
        readonly property real coverSize: root.showLyricsColumn
                                          ? Math.min(leftColWidth, Math.max(230, height * 0.45))
                                          : Math.min(leftColWidth, Math.max(260, height * 0.52))

        // Wide Mode Left Column (glides to horizontal center when no lyrics / instrumental)
        Item {
            id: leftColumn
            visible: !root.narrowMode
            width: wideStage.leftColWidth
            height: leftInner.implicitHeight
            anchors.verticalCenter: parent.verticalCenter
            x: root.showLyricsColumn ? 0 : Math.round((wideStage.width - width) / 2)

            Behavior on x { NumberAnimation { duration: 480; easing.type: Easing.InOutCubic } }
            Behavior on width { NumberAnimation { duration: 480; easing.type: Easing.InOutCubic } }

            ColumnLayout {
                id: leftInner
                width: parent.width
                spacing: 18

                // Static High-Resolution Artwork (never rotates; subtle pause scale 0.94)
                Item {
                    id: wideCoverAnchor
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: wideStage.coverSize
                    Layout.preferredHeight: wideStage.coverSize
                    opacity: (root.isHeroFlightActive && !root.narrowMode) ? 0.0 : 1.0

                    Behavior on Layout.preferredWidth { NumberAnimation { duration: 480; easing.type: Easing.InOutCubic } }
                    Behavior on Layout.preferredHeight { NumberAnimation { duration: 480; easing.type: Easing.InOutCubic } }

                    Item {
                        anchors.fill: parent
                        scale: appController.isPlaying ? 1.0 : 0.94
                        Behavior on scale { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }

                        RoundedCoverArt {
                            anchors.fill: parent
                            sourceUrl: appController.playingCoverUrl
                            radius: 10
                            fallbackColor: "#2C2C2E"
                            fallbackIcon: "music-note"
                            fallbackIconSize: 64
                            fallbackIconColor: "#58FFFFFF"
                            decodeSize: 768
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

                // Track Identity + Love SVG (glides smoothly up behind expanding Hero cover)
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
                        height: 26; width: retryRow.implicitWidth + 16; radius: 7
                        color: retryNoLyrMouse.containsMouse ? "#24FFFFFF" : "#14FFFFFF"
                        Row {
                            id: retryRow; anchors.centerIn: parent; spacing: 5
                            SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "refresh"; size: 12; color: "#DCE0E8" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "重搜"; color: "#DCE0E8"; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: retryNoLyrMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: appController.refetchLyrics()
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

            readonly property real miniCenterCover: Math.max(160, Math.min(260, wideStage.width - 56, wideStage.height - 96))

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

                    RoundedCoverArt {
                        anchors.fill: parent
                        sourceUrl: appController.playingCoverUrl
                        radius: 10
                        fallbackColor: "#2C2C2E"
                        fallbackIcon: "music-note"
                        fallbackIconSize: 52
                        fallbackIconColor: "#58FFFFFF"
                        decodeSize: 512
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
                    height: 26; width: nImpTxt.implicitWidth + 16; radius: 7; color: "#18FFFFFF"
                    Text { id: nImpTxt; anchors.centerIn: parent; text: "导入"; color: "#E5E5EA"; font.pixelSize: 11 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: lyricFileDialog.open() }
                }
            }
        }

        // Flowing Lyrics Hall (Right column in wide mode; full center stage in narrow mode)
        Item {
            id: lyricsColumn
            x: root.narrowMode ? 0 : (leftColumn.x + leftColumn.width + Math.max(40, wideStage.width * 0.055))
            y: (1.0 - root.stageReveal) * 32
            width: root.narrowMode ? wideStage.width : Math.max(120, wideStage.width - x)
            height: wideStage.height

            opacity: (root.showLyricsColumn ? 1.0 : 0.0) * root.stageReveal
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            readonly property int lyricFontSize: root.narrowMode ? 22 : 29
            readonly property int transFontSize: root.narrowMode ? 14 : 16

            // Soft top & bottom gradient edge fade mask
            Item {
                id: lyricFadeMask
                anchors.fill: parent
                visible: false
                layer.enabled: true

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.00; color: "#00000000" }
                        GradientStop { position: 0.12; color: "#FFFFFFFF" }
                        GradientStop { position: 0.85; color: "#FFFFFFFF" }
                        GradientStop { position: 1.00; color: "#00000000" }
                    }
                }
            }

            Item {
                id: lyricListContainer
                anchors.fill: parent
                visible: false
                layer.enabled: true

                ListView {
                    id: lyricList
                    anchors.fill: parent
                    clip: true
                    model: lyricModel
                    spacing: root.narrowMode ? 20 : 26
                    topMargin: height * 0.36
                    bottomMargin: height * 0.48
                    cacheBuffer: 600
                    boundsBehavior: Flickable.DragOverBounds

                    preferredHighlightBegin: height * 0.36
                    preferredHighlightEnd: height * 0.36
                    highlightRangeMode: (!root.userScrolling && lyricModel.isSynced)
                                        ? ListView.StrictlyEnforceRange
                                        : ListView.NoHighlightRange
                    highlightMoveDuration: 520

                    onMovementStarted: root.engageUserScroll()

                    WheelHandler {
                        onWheel: function(event) {
                            root.engageUserScroll()
                            var nextY = lyricList.contentY - event.angleDelta.y * 0.65
                            var minY = -lyricList.topMargin
                            var maxY = Math.max(minY, lyricList.contentHeight - lyricList.height + lyricList.bottomMargin)
                            lyricList.contentY = Math.max(minY, Math.min(maxY, nextY))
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
                        readonly property real distanceOpacity: {
                            if (!lyricModel.isSynced) return 0.90
                            if (isActive) return 1.0
                            if (dist === 1) return 0.44
                            if (dist === 2) return 0.27
                            return 0.16
                        }
                        readonly property real distanceScale: {
                            if (!lyricModel.isSynced) return 1.0
                            if (isActive) return 1.0
                            if (dist === 1) return 0.94
                            if (dist === 2) return 0.91
                            return 0.88
                        }

                        width: lyricList.width - 8
                        height: lineInner.implicitHeight + 10

                        Item {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            height: lineInner.implicitHeight
                            transformOrigin: Item.Left
                            scale: lineDelegate.distanceScale
                            opacity: lineHover.containsMouse && !lineDelegate.isActive
                                     ? Math.min(0.75, lineDelegate.distanceOpacity + 0.28)
                                     : lineDelegate.distanceOpacity

                            Behavior on scale { NumberAnimation { duration: 340; easing.type: Easing.OutCubic } }
                            Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

                            Column {
                                id: lineInner
                                width: parent.width
                                spacing: 5

                                // Romaji above main text (active & next line only)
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

                                // Interlude 3 breathing luminous dots
                                Row {
                                    visible: lineDelegate.isInterlude
                                    spacing: 11
                                    height: 32

                                    Repeater {
                                        model: 3
                                        Rectangle {
                                            required property int index
                                            anchors.verticalCenter: parent.verticalCenter
                                            readonly property real progress: lineDelegate.isActive
                                                                             ? Math.max(0, Math.min(1, lyricModel.activeLineProgress * 3.0 - index))
                                                                             : 0.2
                                            width: 10
                                            height: 10
                                            radius: 5
                                            color: "#FFFFFF"
                                            opacity: lineDelegate.isActive ? (0.28 + 0.72 * progress) : 0.28
                                            scale: lineDelegate.isActive ? (0.82 + 0.28 * progress) : 0.85
                                        }
                                    }
                                }

                                // Apple Music signature word-by-word sweep:
                                // actively sung character smoothly enlarges, floats gently upward & blooms softly!
                                Flow {
                                    width: parent.width
                                    visible: !lineDelegate.isInterlude && lineDelegate.isActive && lineDelegate.hasWords
                                    spacing: 0

                                    Repeater {
                                        model: (lineDelegate.isActive && lineDelegate.hasWords) ? lineDelegate.words : []

                                        Item {
                                            id: wordSlot
                                            required property var modelData
                                            readonly property real durMs: Math.max(80, modelData.endMs - modelData.startMs)
                                            readonly property real wordProg: {
                                                var pos = lyricModel.currentPositionMs
                                                var s = modelData.startMs
                                                var e = modelData.endMs
                                                if (pos <= s) return 0.0
                                                if (pos >= e || e <= s) return 1.0
                                                return (pos - s) / (e - s)
                                            }
                                            readonly property bool isSinging: wordProg > 0.0 && wordProg < 1.0
                                            readonly property bool isDone: wordProg >= 1.0
                                            readonly property bool isLongNote: durMs >= 580
                                            readonly property real maxScaleDelta: (modelData.text.trim().length <= 2) ? 0.14 : 0.085

                                            // Elastic attack -> proud sustain -> gentle settle envelope
                                            readonly property real targetLift: {
                                                if (wordProg <= 0.0) return 0.0
                                                if (wordProg >= 1.0) return 0.14
                                                var attack = Math.sin(Math.min(1.0, wordProg / 0.26) * Math.PI * 0.5)
                                                var tail = wordProg > 0.80 ? (1.0 - ((wordProg - 0.80) / 0.20) * 0.42) : 1.0
                                                return attack * tail
                                            }
                                            property real smoothLift: targetLift
                                            Behavior on smoothLift {
                                                NumberAnimation { duration: 145; easing.type: Easing.OutCubic }
                                            }

                                            width: wordBase.implicitWidth
                                            height: wordBase.implicitHeight + 6
                                            z: isSinging ? 20 : (isDone ? 5 : 1)

                                            Item {
                                                id: glyphMotion
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                height: wordBase.implicitHeight
                                                transformOrigin: Item.Bottom
                                                scale: 1.0 + wordSlot.maxScaleDelta * wordSlot.smoothLift
                                                y: -3.8 * wordSlot.smoothLift

                                                // Subtle luminous vocal bloom behind actively sung syllable
                                                Text {
                                                    anchors.centerIn: wordBase
                                                    text: wordSlot.modelData.text
                                                    color: "#FFFFFF"
                                                    font.pixelSize: lyricsColumn.lyricFontSize
                                                    font.weight: Font.Bold
                                                    scale: wordSlot.isLongNote ? 1.07 : 1.04
                                                    opacity: wordSlot.isSinging
                                                             ? ((wordSlot.isLongNote ? 0.30 : 0.20) * wordSlot.smoothLift)
                                                             : 0.0
                                                    visible: opacity > 0.01
                                                    Behavior on opacity { NumberAnimation { duration: 160 } }
                                                }

                                                // Upcoming translucent base glyph
                                                Text {
                                                    id: wordBase
                                                    text: wordSlot.modelData.text
                                                    color: "#52FFFFFF"
                                                    font.pixelSize: lyricsColumn.lyricFontSize
                                                    font.weight: Font.Bold
                                                }

                                                // Liquid left-to-right bright white fill
                                                Item {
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

                                // Standard line text
                                Text {
                                    width: parent.width
                                    visible: !lineDelegate.isInterlude && !(lineDelegate.isActive && lineDelegate.hasWords)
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
                                }
                            }
                        }
                    }
                }
            }

            MultiEffect {
                anchors.fill: parent
                source: lyricListContainer
                maskEnabled: true
                maskSource: lyricFadeMask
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
    // NARROW MODE BOTTOM INTEGRATED TRANSPORT BAR (width < 760, 10%-margin seek bar)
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

        // Upper transport row (56px)
        Item {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 56

            // Left: Love & Desktop lyrics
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

            // Strictly centered transport controls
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

            // Right: Translation / Romaji / Volume popup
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

        // Bottom 10%-margin full-span progress bar (identical design grammar to PlayerBar)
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

            // Subtle divider + Frameless Window Controls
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

    // Lyric Tools Popover (Offset ±100ms/±500ms, Refetch, Import Local)
    Rectangle {
        id: toolsPopover
        anchors.top: parent.top
        anchors.topMargin: root.narrowMode ? 64 : 56
        anchors.right: parent.right
        anchors.rightMargin: root.narrowMode ? 14 : 24
        width: Math.min(280, parent.width - 28)
        height: toolsCol.implicitHeight + 24
        radius: 12
        color: "#F418181C"
        border.width: 1
        border.color: "#28FFFFFF"
        visible: root.toolsOpen
        z: 45

        ColumnLayout {
            id: toolsCol
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Text { text: "时间轴偏移"; color: "#E5E5EA"; font.pixelSize: 12; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                Text { text: lyricModel.sourceLabel; color: "#8E8E93"; font.pixelSize: 11 }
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

            Rectangle { Layout.fillWidth: true; height: 1; color: "#18FFFFFF" }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    Layout.fillWidth: true; height: 32; radius: 7
                    color: refetchBtnMouse.containsMouse ? "#28FFFFFF" : "#14FFFFFF"
                    Row {
                        anchors.centerIn: parent; spacing: 5
                        SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "refresh"; size: 13; color: "#F2F2F7" }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "重新搜索"; color: "#F2F2F7"; font.pixelSize: 12 }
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
                        anchors.centerIn: parent; spacing: 5
                        SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "folder-plus"; size: 13; color: "#F2F2F7" }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "导入本地"; color: "#F2F2F7"; font.pixelSize: 12 }
                    }
                    MouseArea {
                        id: importLrcMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { root.toolsOpen = false; lyricFileDialog.open() }
                    }
                }
            }
        }
    }

    // =========================================================================
    // SHARED-ELEMENT HERO COVER FLYER (PlayerBar 40x40 mini cover <-> Fullscreen Artwork)
    // =========================================================================
    Item {
        id: heroCoverFlyer
        z: 80
        visible: root.isHeroFlightActive
        readonly property real t: root.openProgress
        readonly property real liftArc: Math.sin(t * Math.PI)
        // Curved upward arc: gently arcs upward as the cover grows from bottom-left dock into listening hall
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
