import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

Rectangle {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

    signal immersiveRequested()
    signal eqRequested()
    signal audioOutputRequested()
    signal playingAlbumRequested(var heroRect)

    property color dockColor: themeSpec ? themeSpec.bgDock : "#F2131418"
    property color accentColor: themeSpec ? themeSpec.accent : "#EAEAF0"
    property color separatorColor: themeSpec ? themeSpec.borderSubtle : "#14FFFFFF"

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)

    height: 86
    color: dockColor
    Behavior on color { ColorAnimation { duration: 420; easing.type: Easing.InOutQuad } }

    property bool draggingSeek: false
    property real dragSeekMs: 0
    property bool heroCoverHidden: false
    property real deckCatchScale: 1.0
    property real deckCatchGlow: 0.0

    function getMiniCoverWindowRect() {
        var pt = miniArtBox.mapToItem(null, 0, 0)
        return { x: pt.x, y: pt.y, size: miniArtBox.width }
    }

    function triggerDeckCatchPulse() {
        deckCatchAnim.restart()
    }

    ParallelAnimation {
        id: deckCatchAnim
        SequentialAnimation {
            NumberAnimation { target: root; property: "deckCatchScale"; to: 1.11; duration: 150; easing.type: Easing.OutCubic }
            NumberAnimation { target: root; property: "deckCatchScale"; to: 1.00; duration: 300; easing.type: Easing.OutBack }
        }
        SequentialAnimation {
            NumberAnimation { target: root; property: "deckCatchGlow"; to: 0.85; duration: 140; easing.type: Easing.OutCubic }
            NumberAnimation { target: root; property: "deckCatchGlow"; to: 0.00; duration: 420; easing.type: Easing.OutQuad }
        }
    }

    readonly property bool compactMode: width < 680
    readonly property bool ultraNarrow: width < 460
    readonly property int rightToolSpacing: ultraNarrow ? 2 : 6
    readonly property int rightAvailableWidth: Math.max(0, Math.floor(width / 2) - 86 - (ultraNarrow ? 10 : 18))
    readonly property int rightIconCount: 3 + (appController.hasActivePlayback ? 2 : 0) +
                                          (appController.hasActivePlayback && appController.desktopLyricEnabled && appController.desktopLyricLocked ? 1 : 0)
    readonly property int rightIconsWidth: rightIconCount * 32 + Math.max(0, rightIconCount - 1) * rightToolSpacing
    readonly property bool showInlineVolumeSlider: !compactMode && (rightAvailableWidth >= rightIconsWidth + 86)
    readonly property bool showQualityBadge: appController.playingQualityBadge !== "" &&
                                             (rightAvailableWidth >= rightIconsWidth + (showInlineVolumeSlider ? 86 : 0) + qualityBadgeMeasure.implicitWidth + 32)
    readonly property string volumeIconName: (appController.isMuted || appController.volume <= 0.01)
                                             ? "volume-mute"
                                             : (appController.volume < 0.5 ? "volume-low" : "volume-high")

    // Invisible metric probe so quality badge visibility never causes layout feedback loops
    Text {
        id: qualityBadgeMeasure
        visible: false
        text: appController.playingQualityBadge
        font.family: Theme.fontFamily
        font.pixelSize: 10
        font.weight: Font.Medium
        font.features: ({ "tnum": 1 })
    }

    QtObject {
        id: playerCreamGroup
        property var meltedButton: null
    }

    // Top 1px subtle architectural separator
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: root.separatorColor
    }

    // Upper Row (54px, high z so upward-melting CreamButtons float cleanly above dock top!)
    Item {
        id: topRow
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 54
        z: 30

        readonly property int sideMaxWidth: Math.max(40, Math.floor(width / 2) - 84)

        // Left: 40x40 static artwork + track/artist + heart SVG
        RowLayout {
            anchors.left: parent.left
            anchors.leftMargin: root.ultraNarrow ? 12 : 18
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(40, topRow.sideMaxWidth - (root.ultraNarrow ? 14 : 24))
            spacing: 10

            Item {
                id: miniArtBox
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                scale: root.deckCatchScale
                opacity: root.heroCoverHidden ? 0.0 : 1.0
                Behavior on opacity { NumberAnimation { duration: 75 } }

                RoundedCoverArt {
                    anchors.fill: parent
                    themeSpec: root.themeSpec
                    sourceUrl: appController.playingCoverUrl
                    radius: 6
                    fallbackIcon: "music-note"
                    fallbackIconSize: 18
                    decodeSize: 128
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "#78000000"
                    opacity: (appController.hasActivePlayback && miniCoverMouse.containsMouse) ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 140 } }

                    SvgIcon {
                        anchors.centerIn: parent
                        name: "expand"
                        size: 16
                        color: "#FFFFFF"
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "transparent"
                    border.width: root.deckCatchGlow > 0.05 ? 1.5 : 1
                    border.color: root.deckCatchGlow > 0.05
                                  ? Theme.withAlpha(appController.playingAccentColor !== "" ? appController.playingAccentColor : root.accentColor,
                                                    0.22 + 0.65 * root.deckCatchGlow)
                                  : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")
                }

                MouseArea {
                    id: miniCoverMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: appController.hasActivePlayback ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: {
                        if (appController.hasActivePlayback) root.immersiveRequested()
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        Layout.fillWidth: true
                        text: appController.hasActivePlayback ? appController.playingTrackTitle : "未在播放"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        elide: Text.ElideRight

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: appController.hasActivePlayback ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (appController.hasActivePlayback) root.immersiveRequested()
                            }
                        }
                    }

                    Item {
                        visible: appController.hasActivePlayback && !root.ultraNarrow
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22

                        SvgIcon {
                            anchors.centerIn: parent
                            name: appController.playingTrackLoved ? "heart-filled" : "heart-outline"
                            size: 14
                            color: appController.playingTrackLoved
                                   ? "#FA4B66"
                                   : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appController.toggleTrackLoved(appController.playingTrackId)
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: appController.hasActivePlayback
                          ? (root.ultraNarrow
                             ? appController.playingTrackArtist
                             : (appController.playingTrackArtist + " — " + appController.playingAlbumTitle))
                          : "选择一张专辑开始聆听"
                    color: albumSubMouse.containsMouse && appController.hasActivePlayback
                           ? (root.themeSpec ? root.themeSpec.textPrimary : "#C8C8CE")
                           : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight

                    MouseArea {
                        id: albumSubMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: appController.hasActivePlayback ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            var pt = miniArtBox.mapToItem(null, 0, 0)
                            root.playingAlbumRequested({ x: pt.x, y: pt.y, size: miniArtBox.width })
                        }
                    }
                }
            }
        }

        // Center: Strictly centered SVG transport controls (theme-adaptive!)
        Row {
            anchors.centerIn: parent
            spacing: root.ultraNarrow ? 14 : 20

            Item {
                width: 28
                height: 28
                anchors.verticalCenter: parent.verticalCenter
                opacity: (appController.canGoPrevious || appController.positionMs > 3000) ? 1.0 : 0.34
                Behavior on opacity { NumberAnimation { duration: 140 } }

                SvgIcon {
                    anchors.centerIn: parent
                    name: "prev"
                    size: 18
                    color: prevMouse.containsMouse
                           ? (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                           : (root.themeSpec ? root.themeSpec.iconDefault : "#D6D6DC")
                }

                MouseArea {
                    id: prevMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: appController.hasActivePlayback
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: appController.previousTrack()
                }
            }

            Rectangle {
                width: 34
                height: 34
                radius: 17
                anchors.verticalCenter: parent.verticalCenter
                color: root.lightSurface
                       ? (playMouse.containsMouse ? "#2B2D35" : "#191A1E")
                       : (playMouse.containsMouse ? "#FFFFFF" : "#EBEBF0")
                scale: playMouse.pressed ? 0.93 : 1.0
                Behavior on scale { NumberAnimation { duration: 100 } }
                Behavior on color { ColorAnimation { duration: 140 } }

                SvgIcon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: appController.isPlaying ? 0 : 1
                    name: appController.isPlaying ? "pause" : "play"
                    size: 16
                    color: root.lightSurface ? "#FFFFFF" : "#141416"
                }

                MouseArea {
                    id: playMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: appController.togglePlayPause()
                }
            }

            Item {
                width: 28
                height: 28
                anchors.verticalCenter: parent.verticalCenter
                opacity: appController.canGoNext ? 1.0 : 0.34
                Behavior on opacity { NumberAnimation { duration: 140 } }

                SvgIcon {
                    anchors.centerIn: parent
                    name: "next"
                    size: 18
                    color: nextMouse.containsMouse
                           ? (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                           : (root.themeSpec ? root.themeSpec.iconDefault : "#D6D6DC")
                }

                MouseArea {
                    id: nextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: appController.canGoNext
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: appController.nextTrack()
                }
            }
        }

        // Right: Refined 1px lossless micro-pill + Upward-Melting CreamButton tools
        Row {
            anchors.right: parent.right
            anchors.rightMargin: root.ultraNarrow ? 10 : 18
            y: 11
            spacing: root.rightToolSpacing

            // Refined 1px thin-bordered lossless quality micro-pill
            Item {
                visible: root.showQualityBadge
                width: qualityPill.width + 6
                height: 32

                Rectangle {
                    id: qualityPill
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    height: 20
                    width: qualityBadgeTxt.implicitWidth + 14
                    radius: 5
                    color: root.lightSurface ? "#0A191A1E" : "#0EFFFFFF"
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF"

                    Text {
                        id: qualityBadgeTxt
                        anchors.centerIn: parent
                        text: appController.playingQualityBadge
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#989AA4"
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.weight: Font.Medium
                        font.features: ({ "tnum": 1 })
                        font.letterSpacing: 0.2
                    }
                }
            }

            CreamButton {
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: audioOutputController.dualOutputActive ? "dual-output" : "output-device"
                label: "音频输出"
                iconSize: 15
                active: audioOutputController.exclusiveActive || audioOutputController.dualOutputActive
                hasBadgeDot: audioOutputController.exclusiveActive || audioOutputController.dualOutputActive
                badgeColor: audioOutputController.exclusiveActive ? "#E8C372" : (root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF")
                groupState: playerCreamGroup
                onClicked: root.audioOutputRequested()
            }

            CreamButton {
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: "tune"
                label: "均衡器"
                iconSize: 15
                active: eqController.anyChannelEnabled
                hasBadgeDot: eqController.anyChannelEnabled
                badgeColor: root.lightSurface ? root.themeSpec.accent : appController.playingAccentColor
                groupState: playerCreamGroup
                onClicked: root.eqRequested()
            }

            CreamButton {
                visible: appController.hasActivePlayback
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: "desktop-lyrics"
                label: "桌面歌词"
                iconSize: 16
                active: appController.desktopLyricEnabled
                hasBadgeDot: appController.desktopLyricEnabled
                badgeColor: root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF"
                groupState: playerCreamGroup
                onClicked: appController.desktopLyricEnabled = !appController.desktopLyricEnabled
            }

            CreamButton {
                visible: appController.hasActivePlayback && appController.desktopLyricEnabled && appController.desktopLyricLocked
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: "unlock"
                label: "解锁穿透"
                iconSize: 15
                iconColor: "#E5AE32"
                activeIconColor: "#E5AE32"
                groupState: playerCreamGroup
                onClicked: appController.desktopLyricLocked = false
            }

            CreamButton {
                visible: appController.hasActivePlayback
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: "expand"
                label: "全屏歌词"
                iconSize: 15
                groupState: playerCreamGroup
                onClicked: root.immersiveRequested()
            }

            CreamButton {
                id: volBtn
                themeSpec: root.themeSpec
                meltDirection: "up"
                iconName: root.volumeIconName
                label: !root.showInlineVolumeSlider ? "调节音量" : (appController.isMuted ? "取消静音" : "静音")
                iconSize: 16
                active: volumePopup.visible
                groupState: playerCreamGroup
                onClicked: {
                    if (!root.showInlineVolumeSlider) {
                        if (volumePopup.visible) volumePopup.close()
                        else volumePopup.open()
                    } else {
                        appController.toggleMute()
                    }
                }

                // Compact-window floating volume popover
                Popup {
                    id: volumePopup
                    x: Math.round((parent.width - width) / 2) - 44
                    y: -height - 10
                    width: 146
                    height: 38
                    padding: 0
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                    background: Rectangle {
                        radius: 10
                        color: root.themeSpec ? root.themeSpec.surfaceRaised : "#F51C1C20"
                        border.width: 1
                        border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#26FFFFFF"
                    }

                    contentItem: RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 12
                        spacing: 8

                        Item {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            SvgIcon {
                                anchors.centerIn: parent
                                name: root.volumeIconName
                                size: 15
                                color: root.themeSpec ? root.themeSpec.iconDefault : "#D6D6DC"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appController.toggleMute()
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            height: 18

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                height: popVolMouse.containsMouse || popVolMouse.pressed ? 5 : 3
                                radius: height / 2
                                color: root.lightSurface ? "#1E191A1E" : "#26FFFFFF"

                                Rectangle {
                                    width: parent.width * (appController.isMuted ? 0 : appController.volume)
                                    height: parent.height
                                    radius: parent.radius
                                    color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                }
                            }

                            MouseArea {
                                id: popVolMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onPressed: function(mouse) {
                                    appController.volume = Math.max(0, Math.min(1, mouse.x / width))
                                }
                                onPositionChanged: function(mouse) {
                                    if (pressed) appController.volume = Math.max(0, Math.min(1, mouse.x / width))
                                }
                            }
                        }
                    }
                }
            }

            // Inline thin volume rail (only when guaranteed clear of center transport controls)
            Item {
                visible: root.showInlineVolumeSlider
                width: 74
                height: 32

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: volMouse.containsMouse || volMouse.pressed ? 5 : 3
                    radius: height / 2
                    color: root.lightSurface ? "#1A191A1E" : "#24FFFFFF"
                    Behavior on height { NumberAnimation { duration: 120 } }

                    Rectangle {
                        width: parent.width * (appController.isMuted ? 0 : appController.volume)
                        height: parent.height
                        radius: parent.radius
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#E5E5EA"
                    }
                }

                MouseArea {
                    id: volMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onPressed: function(mouse) {
                        appController.volume = Math.max(0, Math.min(1, mouse.x / width))
                    }
                    onPositionChanged: function(mouse) {
                        if (pressed) appController.volume = Math.max(0, Math.min(1, mouse.x / width))
                    }
                }
            }
        }
    }

    // Bottom Row (26px): Exact 10% left & right margins, central 80% progress rail
    // with hover scrub thumb (10px) + floating timestamp preview pill!
    Item {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        anchors.leftMargin: Math.round(root.width * 0.10)
        anchors.rightMargin: Math.round(root.width * 0.10)
        height: 26
        z: 15

        RowLayout {
            anchors.fill: parent
            spacing: 10

            Text {
                Layout.preferredWidth: 38
                horizontalAlignment: Text.AlignRight
                text: appController.formatTime(root.draggingSeek ? root.dragSeekMs : appController.positionMs)
                color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                font.family: Theme.fontFamily
                font.pixelSize: 11
                font.features: ({ "tnum": 1 })
            }

            Item {
                id: seekBar
                Layout.fillWidth: true
                height: 22

                readonly property bool seekActive: (seekMouse.containsMouse || root.draggingSeek) && appController.durationMs > 0
                property real hoverRatio: 0.0
                property real progressRatio: {
                    if (appController.durationMs <= 0) return 0
                    var cur = root.draggingSeek ? root.dragSeekMs : appController.positionMs
                    return Math.max(0, Math.min(1, cur / appController.durationMs))
                }
                readonly property real previewRatio: root.draggingSeek ? progressRatio : hoverRatio
                readonly property real previewMs: previewRatio * appController.durationMs

                // Floating timestamp preview pill following mouse X over the progress rail
                Rectangle {
                    id: timePreviewPill
                    z: 40
                    y: -25
                    width: previewTxt.implicitWidth + 14
                    height: 20
                    radius: 6
                    x: Math.max(0, Math.min(seekBar.width - width, Math.round(seekBar.width * seekBar.previewRatio - width * 0.5)))
                    color: root.themeSpec ? root.themeSpec.surfaceRaised : "#F624262E"
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#2CFFFFFF"
                    opacity: seekBar.seekActive ? 1.0 : 0.0
                    scale: seekBar.seekActive ? 1.0 : 0.90
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    Text {
                        id: previewTxt
                        anchors.centerIn: parent
                        text: appController.formatTime(Math.round(seekBar.previewMs))
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.weight: Font.Medium
                        font.features: ({ "tnum": 1 })
                    }
                }

                // Progress rail track
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: seekBar.seekActive ? 5 : 3
                    radius: height / 2
                    color: root.lightSurface ? "#1A191A1E" : "#22FFFFFF"
                    Behavior on height { NumberAnimation { duration: 120 } }

                    // Subtle hover ghost fill up to pointer X
                    Rectangle {
                        visible: seekMouse.containsMouse && !root.draggingSeek && appController.durationMs > 0
                        width: parent.width * seekBar.hoverRatio
                        height: parent.height
                        radius: parent.radius
                        color: root.lightSurface ? "#1A191A1E" : "#1CFFFFFF"
                    }

                    // Active playback fill
                    Rectangle {
                        width: parent.width * seekBar.progressRatio
                        height: parent.height
                        radius: parent.radius
                        color: root.accentColor
                        Behavior on color { ColorAnimation { duration: 420 } }
                    }
                }

                // Crisp 10px hover/drag scrub thumb
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(-5, Math.min(seekBar.width - 5, Math.round(seekBar.width * seekBar.progressRatio - 5)))
                    width: 10
                    height: 10
                    radius: 5
                    color: root.lightSurface ? root.themeSpec.accent : "#FFFFFF"
                    border.width: 1.5
                    border.color: root.lightSurface ? "#FFFFFF" : root.dockColor
                    opacity: seekBar.seekActive ? 1.0 : 0.0
                    scale: root.draggingSeek ? 1.18 : (seekBar.seekActive ? 1.0 : 0.4)
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                }

                MouseArea {
                    id: seekMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: appController.durationMs > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onPressed: function(mouse) {
                        if (appController.durationMs <= 0) return
                        var ratio = Math.max(0, Math.min(1, mouse.x / Math.max(1, width)))
                        seekBar.hoverRatio = ratio
                        root.draggingSeek = true
                        root.dragSeekMs = ratio * appController.durationMs
                    }
                    onPositionChanged: function(mouse) {
                        if (appController.durationMs <= 0) return
                        var ratio = Math.max(0, Math.min(1, mouse.x / Math.max(1, width)))
                        seekBar.hoverRatio = ratio
                        if (root.draggingSeek) {
                            root.dragSeekMs = ratio * appController.durationMs
                        }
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
                Layout.preferredWidth: 38
                text: appController.formatTime(appController.durationMs)
                color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                font.family: Theme.fontFamily
                font.pixelSize: 11
                font.features: ({ "tnum": 1 })
            }
        }
    }
}
