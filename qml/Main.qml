import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import "components"
import "theme"

Window {
    id: mainWindow
    width: 1240
    height: 820
    minimumWidth: 380
    minimumHeight: 540
    visible: true
    title: "FlowAlbum"
    readonly property var activeTheme: Theme.spec(appController.themeId)
    readonly property bool lightSurface: Boolean(activeTheme && activeTheme.isLight)
    color: activeTheme.bgCanvas
    Behavior on color { ColorAnimation { duration: 420; easing.type: Easing.InOutQuad } }
    flags: Qt.Window | Qt.FramelessWindowHint

    property bool nowPlayingOpen: false
    property real npHeroX: 18
    property real npHeroY: 740
    property real npHeroSize: 40
    property bool npHasHeroOrigin: false
    property bool searchBarOpen: false

    function openNowPlayingWithHero() {
        if (!appController.hasActivePlayback) return
        var rect = playerBar.getMiniCoverWindowRect()
        if (rect && rect.size > 0) {
            npHeroX = rect.x
            npHeroY = rect.y
            npHeroSize = rect.size
            npHasHeroOrigin = true
        } else {
            npHasHeroOrigin = false
        }
        nowPlayingOpen = true
    }

    function closeNowPlayingWithHero() {
        if (!nowPlayingOpen) return
        var rect = playerBar.getMiniCoverWindowRect()
        if (rect && rect.size > 0) {
            npHeroX = rect.x
            npHeroY = rect.y
            npHeroSize = rect.size
            npHasHeroOrigin = true
        }
        nowPlayingOpen = false
    }

    property bool eqPanelOpen: false
    property bool outputPanelOpen: false
    property bool cdEditorOpen: false
    property bool localEditorOpen: false
    property bool batchScraperOpen: false
    property bool pendingRipAfterFolderPick: false

    // Spatial Hero transition state between Home Cabinet and Album Detail View
    property bool detailShown: false
    property real heroOriginX: 40
    property real heroOriginY: 96
    property real heroOriginSize: 184
    property bool hasHeroOrigin: false
    property bool heroOpenedFromShelf: false
    property var heroActiveAlbumId: -1
    property bool heroActiveIsPhysicalCd: false

    function setHeroOriginFromWindowRect(rect) {
        if (rect && rect.size > 0) {
            var localPt = contentStage.mapFromItem(null, rect.x, rect.y)
            heroOriginX = localPt.x
            heroOriginY = localPt.y
            heroOriginSize = rect.size
            hasHeroOrigin = true
        } else {
            hasHeroOrigin = false
        }
    }

    function openAlbumWithHero(albumId, rect) {
        detailCloseTimer.stop()
        heroOpenedFromShelf = true
        heroActiveAlbumId = albumId
        heroActiveIsPhysicalCd = false
        setHeroOriginFromWindowRect(rect)
        appController.openAlbum(albumId)
        detailShown = true
    }

    function openPhysicalCdWithHero(rect) {
        detailCloseTimer.stop()
        heroOpenedFromShelf = true
        heroActiveAlbumId = -9000
        heroActiveIsPhysicalCd = true
        setHeroOriginFromWindowRect(rect)
        appController.openPhysicalCd()
        detailShown = true
    }

    function openPlayingAlbumWithHero(rect) {
        if (!appController.hasActivePlayback) return
        detailCloseTimer.stop()
        heroOpenedFromShelf = false
        heroActiveAlbumId = appController.isPlayingPhysicalCd ? -9000 : appController.playingAlbumId
        heroActiveIsPhysicalCd = appController.isPlayingPhysicalCd
        setHeroOriginFromWindowRect(rect)
        appController.openPlayingAlbum()
        detailShown = appController.hasSelectedAlbum
    }

    function openLocalMetadataEditor(albumId) {
        if (albumId <= 0) return
        albumMetadataEditor.openForAlbum(albumId)
        localEditorOpen = true
    }

    function closeDetailWithHero() {
        if (!detailShown && !appController.hasSelectedAlbum) return
        // Re-query the album's live resting shelf slot so the returning case ALWAYS lands accurately
        var liveRect = homeCabinet.lookupHeroRectInCabinet(
                           appController.isViewingPhysicalCd ? -9000 : appController.selectedAlbumId,
                           appController.isViewingPhysicalCd
                       )
        if (liveRect && liveRect.size > 0) {
            heroOriginX = liveRect.x
            heroOriginY = liveRect.y
            heroOriginSize = liveRect.size
            hasHeroOrigin = true
            heroOpenedFromShelf = true
        }

        // If this album is actively playing, trigger the PlayerBar deck-catch pulse as the disc stays in deck!
        var viewingPlaying = appController.hasActivePlayback && (
                                 (appController.isViewingPhysicalCd && appController.isPlayingPhysicalCd) ||
                                 (!appController.isViewingPhysicalCd && !appController.isPlayingPhysicalCd &&
                                  appController.selectedAlbumId === appController.playingAlbumId)
                             )
        if (viewingPlaying) {
            playerBar.triggerDeckCatchPulse()
        }

        detailShown = false
        detailCloseTimer.restart()
    }

    Timer {
        id: detailCloseTimer
        interval: 360
        repeat: false
        onTriggered: {
            if (!mainWindow.detailShown) {
                mainWindow.heroActiveAlbumId = -1
                mainWindow.heroActiveIsPhysicalCd = false
                appController.closeAlbum()
            }
        }
    }

    readonly property bool isMaximized: visibility === Window.Maximized

    function toggleMaximize() {
        if (isMaximized) showNormal()
        else showMaximized()
    }

    onClosing: {
        desktopLyricWindow.close()
        Qt.quit()
    }

    FolderDialog {
        id: folderDialog
        title: "选择本地音乐专辑文件夹"
        onAccepted: appController.importFolder(selectedFolder)
    }

    FolderDialog {
        id: ripFolderDialog
        title: "选择 CD 无损抓轨归档根目录"
        onAccepted: {
            if (mainWindow.pendingRipAfterFolderPick) {
                mainWindow.pendingRipAfterFolderPick = false
                cdController.startRipToFolder(selectedFolder)
            } else {
                cdController.setRipOutputRoot(selectedFolder)
            }
        }
        onRejected: {
            mainWindow.pendingRipAfterFolderPick = false
        }
    }

    Connections {
        target: cdController
        function onRipFolderSelectionRequired() {
            mainWindow.pendingRipAfterFolderPick = true
            ripFolderDialog.open()
        }
        function onCdDiscRemoved() {
            mainWindow.cdEditorOpen = false
            if (appController.isViewingPhysicalCd) {
                mainWindow.closeDetailWithHero()
            }
        }
    }

    DesktopLyricWindow {
        id: desktopLyricWindow
    }

    QtObject {
        id: titleCreamGroup
        property var meltedButton: null
    }

    // Main keyboard shortcut scope (automatically yields while typing in search or editor modals)
    Item {
        id: shortcutHost
        anchors.fill: parent
        focus: true

        Keys.onPressed: function(event) {
            if (searchStripInput.activeFocus) {
                if (event.key === Qt.Key_Escape) {
                    searchStripInput.focus = false
                    mainWindow.searchBarOpen = false
                    shortcutHost.forceActiveFocus()
                    event.accepted = true
                }
                return
            }

            if (bookletLightbox.opened) {
                return
            }

            if (mainWindow.localEditorOpen) {
                if (event.key === Qt.Key_Escape) {
                    mainWindow.localEditorOpen = false
                    shortcutHost.forceActiveFocus()
                    event.accepted = true
                }
                return
            }

            if (mainWindow.batchScraperOpen) {
                if (event.key === Qt.Key_Escape) {
                    mainWindow.batchScraperOpen = false
                    shortcutHost.forceActiveFocus()
                    event.accepted = true
                }
                return
            }

            if (mainWindow.cdEditorOpen) {
                if (event.key === Qt.Key_Escape) {
                    mainWindow.cdEditorOpen = false
                    shortcutHost.forceActiveFocus()
                    event.accepted = true
                }
                return
            }

            if (event.key === Qt.Key_Escape) {
                if (mainWindow.outputPanelOpen) {
                    mainWindow.outputPanelOpen = false
                    event.accepted = true
                } else if (mainWindow.eqPanelOpen) {
                    mainWindow.eqPanelOpen = false
                    event.accepted = true
                } else if (mainWindow.nowPlayingOpen) {
                    mainWindow.closeNowPlayingWithHero()
                    event.accepted = true
                } else if (mainWindow.searchBarOpen) {
                    mainWindow.searchBarOpen = false
                    event.accepted = true
                } else if (mainWindow.detailShown || appController.hasSelectedAlbum) {
                    mainWindow.closeDetailWithHero()
                    event.accepted = true
                }
            } else if (event.key === Qt.Key_Space) {
                appController.togglePlayPause()
                event.accepted = true
            } else if (event.key === Qt.Key_Left) {
                if (event.modifiers & Qt.ControlModifier) appController.previousTrack()
                else appController.seekRelativeMs(-5000)
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                if (event.modifiers & Qt.ControlModifier) appController.nextTrack()
                else appController.seekRelativeMs(5000)
                event.accepted = true
            } else if (event.key === Qt.Key_M) {
                appController.toggleMute()
                event.accepted = true
            } else if (event.key === Qt.Key_E) {
                mainWindow.outputPanelOpen = false
                mainWindow.eqPanelOpen = !mainWindow.eqPanelOpen
                event.accepted = true
            } else if (event.key === Qt.Key_O) {
                mainWindow.eqPanelOpen = false
                mainWindow.outputPanelOpen = !mainWindow.outputPanelOpen
                event.accepted = true
            } else if (event.key === Qt.Key_F || event.key === Qt.Key_L) {
                if (appController.hasActivePlayback) {
                    if (mainWindow.nowPlayingOpen) mainWindow.closeNowPlayingWithHero()
                    else mainWindow.openNowPlayingWithHero()
                    event.accepted = true
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // =================================================================
            // ULTRA-CLEAN FRAMELESS TITLEBAR (100% CreamButton 2.0 + Theme Tokens)
            // =================================================================
            Rectangle {
                id: titleBar
                Layout.fillWidth: true
                height: 52
                color: mainWindow.activeTheme.bgChrome
                Behavior on color { ColorAnimation { duration: 420; easing.type: Easing.InOutQuad } }
                z: 35

                // Drag to move window, double-click to maximize/restore
                MouseArea {
                    anchors.fill: parent
                    onPressed: mainWindow.startSystemMove()
                    onDoubleClicked: mainWindow.toggleMaximize()
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: mainWindow.activeTheme.borderSubtle
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: mainWindow.width < 460 ? 10 : 18
                    anchors.rightMargin: 8
                    spacing: mainWindow.width < 460 ? 4 : 8

                    // Back icon button when inside AlbumDetailView
                    CreamButton {
                        visible: mainWindow.detailShown
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 10
                        themeSpec: mainWindow.activeTheme
                        iconName: "chevron-left"
                        label: "返回专辑柜"
                        iconSize: 16
                        groupState: titleCreamGroup
                        onClicked: mainWindow.closeDetailWithHero()
                    }

                    // Original FlowAlbum SVG Brand Icon + Minimalist Title + count
                    Image {
                        visible: !mainWindow.detailShown
                        source: "qrc:/icons/app-icon.svg"
                        sourceSize: Qt.size(44, 44)
                        width: 22
                        height: 22
                        smooth: true
                        mipmap: true
                    }

                    Text {
                        visible: !mainWindow.detailShown
                        text: "FlowAlbum"
                        color: mainWindow.activeTheme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 15
                        font.weight: Font.Bold
                        font.letterSpacing: 0.3
                    }

                    Text {
                        visible: !mainWindow.detailShown && albumModel.count > 0 && mainWindow.width >= 430
                        text: albumModel.count
                        color: mainWindow.activeTheme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.features: ({ "tnum": 1 })
                    }

                    // Draggable spacer
                    Item { Layout.fillWidth: true }

                    // Subtle scan status text (only while actively scanning on wide windows)
                    Text {
                        visible: appController.isScanning && mainWindow.width >= 680
                        text: appController.scanStatusText
                        color: mainWindow.activeTheme.textSecondary
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        rightPadding: 6
                    }

                    // Pure Icon CreamButton 2.0 Toolbar (fixed slots, zero horizontal shoving)
                    Row {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 10
                        spacing: mainWindow.width < 440 ? 2 : 4
                        z: 20

                        // View Mode: 3D CD Spine Shelf
                        CreamButton {
                            visible: !mainWindow.detailShown
                            themeSpec: mainWindow.activeTheme
                            iconName: "shelf"
                            label: "书脊书架"
                            iconSize: 15
                            active: appController.albumViewMode === "shelf"
                            groupState: titleCreamGroup
                            onClicked: appController.albumViewMode = "shelf"
                        }

                        // View Mode: Flat Cover Grid
                        CreamButton {
                            visible: !mainWindow.detailShown
                            themeSpec: mainWindow.activeTheme
                            iconName: "grid"
                            label: "平面封面"
                            iconSize: 15
                            active: appController.albumViewMode === "grid"
                            groupState: titleCreamGroup
                            onClicked: appController.albumViewMode = "grid"
                        }

                        // Favorites filter toggle
                        CreamButton {
                            visible: !mainWindow.detailShown
                            themeSpec: mainWindow.activeTheme
                            iconName: albumModel.favoritesOnly ? "star-filled" : "star-outline"
                            label: "仅看偏爱"
                            iconSize: 15
                            active: albumModel.favoritesOnly
                            iconColor: albumModel.favoritesOnly ? "#F5C451" : mainWindow.activeTheme.iconDefault
                            activeIconColor: albumModel.favoritesOnly ? "#F5C451" : mainWindow.activeTheme.iconActive
                            hasBadgeDot: albumModel.favoritesOnly
                            badgeColor: "#F5C451"
                            groupState: titleCreamGroup
                            onClicked: albumModel.favoritesOnly = !albumModel.favoritesOnly
                        }

                        // Sort mode popover trigger
                        CreamButton {
                            id: sortBtn
                            visible: !mainWindow.detailShown
                            themeSpec: mainWindow.activeTheme
                            iconName: "sort"
                            label: "排序方式"
                            iconSize: 15
                            active: sortPopup.visible
                            hasBadgeDot: albumModel.sortMode !== 0
                            badgeColor: mainWindow.activeTheme.accentSoft
                            groupState: titleCreamGroup
                            onClicked: sortPopup.visible ? sortPopup.close() : sortPopup.open()

                            Popup {
                                id: sortPopup
                                x: Math.round((parent.width - width) / 2)
                                y: parent.height + 6
                                width: 162
                                padding: 6
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                                enter: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
                                        NumberAnimation { property: "y"; from: sortBtn.height - 2; to: sortBtn.height + 6; duration: 220; easing.type: Easing.OutQuint }
                                    }
                                }
                                exit: Transition {
                                    NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 120; easing.type: Easing.InCubic }
                                }

                                background: Rectangle {
                                    radius: 10
                                    color: mainWindow.activeTheme.surfacePanel
                                    border.width: 1
                                    border.color: mainWindow.activeTheme.borderHighlight
                                }

                                contentItem: ColumnLayout {
                                    spacing: 2
                                    Repeater {
                                        model: ["偏爱优先", "年份（新→旧）", "年份（旧→新）", "按歌手", "按名称"]
                                        Rectangle {
                                            required property int index
                                            required property string modelData
                                            readonly property bool selected: albumModel.sortMode === index
                                            Layout.fillWidth: true
                                            height: 30
                                            radius: 6
                                            color: selected
                                                   ? (mainWindow.lightSurface ? "#18191A1E" : "#22FFFFFF")
                                                   : (sortItemM.containsMouse ? mainWindow.activeTheme.surfaceHover : "transparent")

                                            Row {
                                                anchors.verticalCenter: parent.verticalCenter
                                                anchors.left: parent.left
                                                anchors.leftMargin: 10
                                                spacing: 8
                                                Rectangle {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 5; height: 5; radius: 2.5
                                                    color: mainWindow.activeTheme.accentSoft
                                                    opacity: selected ? 1.0 : 0.0
                                                }
                                                Text {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: modelData
                                                    color: selected ? mainWindow.activeTheme.textPrimary : mainWindow.activeTheme.textSecondary
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 12
                                                    font.weight: selected ? Font.DemiBold : Font.Normal
                                                }
                                            }

                                            MouseArea {
                                                id: sortItemM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: { albumModel.sortMode = index; sortPopup.close() }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Artist filter popover trigger
                        CreamButton {
                            id: artistBtn
                            visible: !mainWindow.detailShown && albumModel.artists.length > 0
                            themeSpec: mainWindow.activeTheme
                            iconName: "filter"
                            label: "按歌手筛选"
                            iconSize: 15
                            active: artistPopup.visible || albumModel.artistFilter !== ""
                            hasBadgeDot: albumModel.artistFilter !== ""
                            badgeColor: mainWindow.activeTheme.accentSoft
                            groupState: titleCreamGroup
                            onClicked: artistPopup.visible ? artistPopup.close() : artistPopup.open()

                            Popup {
                                id: artistPopup
                                x: Math.max(-160, Math.round((parent.width - width) / 2))
                                y: parent.height + 6
                                width: 192
                                padding: 6
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                                enter: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
                                        NumberAnimation { property: "y"; from: artistBtn.height - 2; to: artistBtn.height + 6; duration: 220; easing.type: Easing.OutQuint }
                                    }
                                }
                                exit: Transition {
                                    NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 120; easing.type: Easing.InCubic }
                                }

                                background: Rectangle {
                                    radius: 10
                                    color: mainWindow.activeTheme.surfacePanel
                                    border.width: 1
                                    border.color: mainWindow.activeTheme.borderHighlight
                                }

                                contentItem: ListView {
                                    implicitHeight: Math.min(240, (albumModel.artists.length + 1) * 30)
                                    clip: true
                                    spacing: 2
                                    model: ["全部歌手"].concat(albumModel.artists)
                                    delegate: Rectangle {
                                        required property int index
                                        required property string modelData
                                        readonly property bool selected: (index === 0 && albumModel.artistFilter === "") ||
                                                                         (index > 0 && albumModel.artistFilter === modelData)
                                        width: ListView.view.width
                                        height: 28
                                        radius: 6
                                        color: selected
                                               ? (mainWindow.lightSurface ? "#18191A1E" : "#22FFFFFF")
                                               : (artItemM.containsMouse ? mainWindow.activeTheme.surfaceHover : "transparent")
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left; anchors.leftMargin: 10
                                            anchors.right: parent.right; anchors.rightMargin: 8
                                            text: modelData
                                            color: selected ? mainWindow.activeTheme.textPrimary : mainWindow.activeTheme.textSecondary
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            font.weight: selected ? Font.DemiBold : Font.Normal
                                            elide: Text.ElideRight
                                        }
                                        MouseArea {
                                            id: artItemM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                albumModel.artistFilter = (index === 0) ? "" : modelData
                                                artistPopup.close()
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Search toggle
                        CreamButton {
                            visible: !mainWindow.detailShown
                            themeSpec: mainWindow.activeTheme
                            iconName: "search"
                            label: "搜索专辑"
                            iconSize: 15
                            active: mainWindow.searchBarOpen || albumModel.searchQuery !== ""
                            hasBadgeDot: albumModel.searchQuery !== ""
                            badgeColor: mainWindow.activeTheme.accentSoft
                            groupState: titleCreamGroup
                            onClicked: {
                                mainWindow.searchBarOpen = !mainWindow.searchBarOpen
                                if (mainWindow.searchBarOpen) searchStripInput.forceActiveFocus()
                            }
                        }

                        // Batch Library Metadata & HD Cover Scraper
                        CreamButton {
                            visible: !mainWindow.detailShown && albumModel.count > 0
                            themeSpec: mainWindow.activeTheme
                            iconName: "edit-tag"
                            label: "批量补全"
                            iconSize: 15
                            active: mainWindow.batchScraperOpen || libraryMetaController.isBatchScraping
                            hasBadgeDot: libraryMetaController.isBatchScraping
                            badgeColor: mainWindow.activeTheme.accentSoft
                            groupState: titleCreamGroup
                            onClicked: {
                                mainWindow.batchScraperOpen = true
                            }
                        }

                        // Import local album folder
                        CreamButton {
                            themeSpec: mainWindow.activeTheme
                            iconName: "folder-plus"
                            label: "导入目录"
                            iconSize: 15
                            groupState: titleCreamGroup
                            onClicked: folderDialog.open()
                        }

                        // 7-Theme Palette Switcher (Anodized / Walnut / Light Gallery / Christmas / Halloween / Sakura / Ocean)
                        CreamButton {
                            id: themeBtn
                            themeSpec: mainWindow.activeTheme
                            iconName: "palette"
                            label: "主题风格"
                            iconSize: 15
                            active: themePopup.visible || appController.themeId !== "classic"
                            hasBadgeDot: appController.themeId !== "classic"
                            badgeColor: mainWindow.activeTheme.accent
                            groupState: titleCreamGroup
                            onClicked: themePopup.visible ? themePopup.close() : themePopup.open()

                            Popup {
                                id: themePopup
                                x: Math.max(-188, Math.round((parent.width - width) / 2))
                                y: parent.height + 6
                                width: 214
                                padding: 6
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                                enter: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
                                        NumberAnimation { property: "y"; from: themeBtn.height - 2; to: themeBtn.height + 6; duration: 220; easing.type: Easing.OutQuint }
                                    }
                                }
                                exit: Transition {
                                    NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 120; easing.type: Easing.InCubic }
                                }

                                background: Rectangle {
                                    radius: 11
                                    color: mainWindow.activeTheme.surfacePanel
                                    border.width: 1
                                    border.color: mainWindow.activeTheme.borderHighlight
                                }

                                contentItem: Column {
                                    spacing: 3
                                    Repeater {
                                        model: Theme.presets
                                        Rectangle {
                                            required property var modelData
                                            readonly property bool selected: appController.themeId === modelData.id
                                            width: themePopup.width - 12
                                            height: 34
                                            radius: 7
                                            color: selected
                                                   ? (mainWindow.lightSurface ? "#18191A1E" : "#24FFFFFF")
                                                   : (thItemM.containsMouse ? mainWindow.activeTheme.surfaceHover : "transparent")

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 10
                                                anchors.rightMargin: 10
                                                spacing: 8

                                                // Dual-tone theme swatch
                                                Row {
                                                    spacing: -4
                                                    Rectangle {
                                                        width: 12; height: 12; radius: 6
                                                        color: modelData.bgCanvas
                                                        border.width: 1
                                                        border.color: modelData.isLight ? "#44191A1E" : "#55FFFFFF"
                                                    }
                                                    Rectangle {
                                                        width: 12; height: 12; radius: 6
                                                        color: modelData.accent
                                                        border.width: 1; border.color: "#44000000"
                                                    }
                                                }

                                                Text {
                                                    Layout.fillWidth: true
                                                    text: modelData.name
                                                    color: selected ? mainWindow.activeTheme.textPrimary : mainWindow.activeTheme.textSecondary
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 12
                                                    font.weight: selected ? Font.DemiBold : Font.Normal
                                                }

                                                Text {
                                                    text: modelData.tag
                                                    color: selected ? mainWindow.activeTheme.accentSoft : mainWindow.activeTheme.textMuted
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 10
                                                }
                                            }

                                            MouseArea {
                                                id: thItemM
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    appController.themeId = modelData.id
                                                    themePopup.close()
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Hairline divider before window controls
                    Rectangle {
                        width: 1
                        height: 16
                        color: mainWindow.activeTheme.borderSubtle
                    }

                    // Frameless Window Controls (Min / Max-Restore / Close)
                    Row {
                        spacing: 2

                        Rectangle {
                            width: 30; height: 30; radius: 7
                            color: minM.containsMouse ? mainWindow.activeTheme.surfaceHover : "transparent"
                            SvgIcon { anchors.centerIn: parent; name: "win-min"; size: 14; color: mainWindow.activeTheme.iconDefault }
                            MouseArea { id: minM; anchors.fill: parent; hoverEnabled: true; onClicked: mainWindow.showMinimized() }
                        }

                        Rectangle {
                            width: 30; height: 30; radius: 7
                            color: maxM.containsMouse ? mainWindow.activeTheme.surfaceHover : "transparent"
                            SvgIcon {
                                anchors.centerIn: parent
                                name: mainWindow.isMaximized ? "win-restore" : "win-max"
                                size: 13
                                color: mainWindow.activeTheme.iconDefault
                            }
                            MouseArea { id: maxM; anchors.fill: parent; hoverEnabled: true; onClicked: mainWindow.toggleMaximize() }
                        }

                        Rectangle {
                            width: 30; height: 30; radius: 7
                            color: clsM.containsMouse ? "#D93848" : "transparent"
                            SvgIcon {
                                anchors.centerIn: parent
                                name: "win-close"
                                size: 13
                                color: clsM.containsMouse ? "#FFFFFF" : mainWindow.activeTheme.iconDefault
                            }
                            MouseArea { id: clsM; anchors.fill: parent; hoverEnabled: true; onClicked: mainWindow.close() }
                        }
                    }
                }
            }

            // Sleek Collapsible Search Strip (theme-aware Light & Dark)
            Rectangle {
                readonly property bool stripOpen: mainWindow.searchBarOpen && !mainWindow.detailShown
                Layout.fillWidth: true
                Layout.preferredHeight: stripOpen ? 40 : 0
                opacity: stripOpen ? 1.0 : 0.0
                visible: Layout.preferredHeight > 1 || opacity > 0.01
                clip: true
                color: mainWindow.activeTheme.bgChrome
                z: 25
                Behavior on Layout.preferredHeight { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

                Rectangle {
                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    height: 1; color: mainWindow.activeTheme.borderSubtle
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 16
                    spacing: 8

                    SvgIcon { name: "search"; size: 14; color: mainWindow.activeTheme.textMuted }

                    TextInput {
                        id: searchStripInput
                        Layout.fillWidth: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: mainWindow.activeTheme.textPrimary
                        selectionColor: mainWindow.activeTheme.accentSoft
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        clip: true
                        text: albumModel.searchQuery
                        onTextEdited: albumModel.searchQuery = text

                        Text {
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            text: "搜索专辑、歌手或年份..."
                            color: mainWindow.activeTheme.textMuted
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            visible: searchStripInput.text === ""
                        }
                    }

                    Item {
                        width: 24; height: 24
                        SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 12; color: mainWindow.activeTheme.iconDefault }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                albumModel.searchQuery = ""
                                mainWindow.searchBarOpen = false
                            }
                        }
                    }
                }
            }

            // =================================================================
            // MAIN CONTENT STAGE (Theme Canvas + Hero Detail Transition + Bottom Bar)
            // =================================================================
            Item {
                id: contentStage
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.fill: parent
                    color: mainWindow.activeTheme.bgCanvas
                    Behavior on color { ColorAnimation { duration: 420; easing.type: Easing.InOutQuad } }
                }

                // Architectural Empty Library Welcome State (Dark & Light Gallery harmonious)
                ColumnLayout {
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: -42
                    width: Math.min(parent.width - 48, 380)
                    spacing: 14
                    visible: !mainWindow.detailShown && !appController.hasSelectedAlbum && albumModel.count === 0 && !cdController.hasDisc && !appController.isScanning

                    SvgIcon {
                        Layout.alignment: Qt.AlignHCenter
                        name: "shelf"
                        size: 42
                        color: mainWindow.lightSurface ? "#40191A1E" : "#52FFFFFF"
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "唱片柜还是空的"
                        color: mainWindow.activeTheme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "导入本地无损专辑目录，或插入实体 CD 光碟"
                        color: mainWindow.activeTheme.textSecondary
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 6
                        width: 156
                        height: 38
                        radius: 8
                        color: mainWindow.lightSurface
                               ? (emptyImportMouse.containsMouse ? "#1F4466" : mainWindow.activeTheme.accent)
                               : (emptyImportMouse.containsMouse ? "#FFFFFF" : "#EBEBF0")
                        Behavior on color { ColorAnimation { duration: 140 } }

                        Row {
                            anchors.centerIn: parent
                            spacing: 7
                            SvgIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "folder-plus"
                                size: 15
                                color: mainWindow.lightSurface ? "#FFFFFF" : "#141416"
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "导入音乐目录"
                                color: mainWindow.lightSurface ? "#FFFFFF" : "#141416"
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                        }

                        MouseArea {
                            id: emptyImportMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: folderDialog.open()
                        }
                    }
                }

                // Cinema-Grade Optical Seasonal Atmosphere (non-interactive backdrop layer)
                ThemeAtmosphere {
                    anchors.fill: parent
                    z: 1
                    themeId: appController.themeId
                    active: mainWindow.visibility !== Window.Minimized && !mainWindow.nowPlayingOpen
                }

                // Grouped 3D Physical CD Spine Bookshelf <-> Apple Music Flat Cover Grid
                // Recedes softly into cinematic depth without topMargin drift during Hero return!
                AlbumShelfView {
                    id: homeCabinet
                    anchors.fill: parent
                    z: 2
                    visible: (opacity > 0.01) && (albumModel.count > 0 || cdController.hasDisc)
                    enabled: !mainWindow.detailShown
                    opacity: mainWindow.detailShown ? 0.0 : 1.0
                    scale: mainWindow.detailShown ? 0.94 : 1.0
                    Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: 380; easing.type: Easing.OutCubic } }
                    themeSpec: mainWindow.activeTheme
                    viewMode: appController.albumViewMode
                    groups: albumModel.groupedAlbums
                    shelfPlankColor: mainWindow.activeTheme.shelfPlank
                    heroHiddenAlbumId: (mainWindow.detailShown || albumDetailView.enterProgress > 0.03) ? mainWindow.heroActiveAlbumId : -1
                    heroHiddenPhysicalCd: (mainWindow.detailShown || albumDetailView.enterProgress > 0.03) && mainWindow.heroActiveIsPhysicalCd
                    onAlbumOpened: function(id, rect) { mainWindow.openAlbumWithHero(id, rect) }
                    onAlbumPlayRequested: function(id) { appController.playAlbumFromStart(id) }
                    onAlbumFavoriteToggled: function(id) { appController.toggleAlbumFavorite(id) }
                    onPhysicalCdOpened: function(rect) { mainWindow.openPhysicalCdWithHero(rect) }
                    onPhysicalCdPlayRequested: appController.playPhysicalCdFromStart()
                    onPhysicalCdEditRequested: mainWindow.cdEditorOpen = true
                }

                // Responsive Unified Album & Physical CD Detail View (Zero-Jitter Listening Desk)
                AlbumDetailView {
                    id: albumDetailView
                    anchors.fill: parent
                    z: 6
                    themeSpec: mainWindow.activeTheme
                    opened: mainWindow.detailShown
                    canvasColor: mainWindow.activeTheme.bgCanvas
                    heroOriginX: mainWindow.heroOriginX
                    heroOriginY: mainWindow.heroOriginY
                    heroOriginSize: mainWindow.heroOriginSize
                    hasHeroOrigin: mainWindow.hasHeroOrigin
                    openedFromShelf: mainWindow.heroOpenedFromShelf
                    onBackRequested: mainWindow.closeDetailWithHero()
                    onOpenBookletRequested: bookletLightbox.open(appController.selectedBookletPages, 0)
                    onEditLocalAlbumRequested: mainWindow.openLocalMetadataEditor(appController.selectedAlbumId)
                    onEditCdMetadataRequested: mainWindow.cdEditorOpen = true
                    onChooseRipFolderRequested: {
                        mainWindow.pendingRipAfterFolderPick = false
                        ripFolderDialog.open()
                    }
                }

                // Full-width Seamless Integrated Bottom PlayerBar (upward CreamButton 2.0 + hover scrub thumb)
                PlayerBar {
                    id: playerBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    z: 20
                    themeSpec: mainWindow.activeTheme
                    dockColor: mainWindow.activeTheme.bgDock
                    accentColor: mainWindow.activeTheme.accent
                    separatorColor: mainWindow.activeTheme.borderSubtle
                    heroCoverHidden: nowPlayingOverlay.isHeroFlightActive

                    onPlayingAlbumRequested: function(rect) {
                        mainWindow.openPlayingAlbumWithHero(rect)
                    }

                    onImmersiveRequested: {
                        mainWindow.openNowPlayingWithHero()
                    }
                    onEqRequested: {
                        mainWindow.outputPanelOpen = false
                        mainWindow.eqPanelOpen = !mainWindow.eqPanelOpen
                    }
                    onAudioOutputRequested: {
                        mainWindow.eqPanelOpen = false
                        mainWindow.outputPanelOpen = !mainWindow.outputPanelOpen
                    }
                }
            }
        }

        // WASAPI Device Switching, Exclusive Mode & Dual Simultaneous Output Router
        AudioOutputPanel {
            id: audioOutputPanel
            anchors.fill: parent
            z: 66
            themeSpec: mainWindow.activeTheme
            opened: mainWindow.outputPanelOpen
            onCloseRequested: mainWindow.outputPanelOpen = false
            onOpenEqForChannel: function(ch) {
                eqController.editingChannel = ch
                mainWindow.outputPanelOpen = false
                mainWindow.eqPanelOpen = true
            }
        }

        // Minimalist Biquad 10-band GEQ / PEQ Panel
        EqPanel {
            id: eqPanel
            anchors.fill: parent
            z: 65
            themeSpec: mainWindow.activeTheme
            opened: mainWindow.eqPanelOpen
            onCloseRequested: mainWindow.eqPanelOpen = false
        }

        // Fullscreen Immersive Lyrics Hall (Apple Music V2 Liquid Sweep + Physics Motion)
        NowPlayingOverlay {
            id: nowPlayingOverlay
            anchors.fill: parent
            hostWindow: mainWindow
            z: 50
            opened: mainWindow.nowPlayingOpen
            heroOriginX: mainWindow.npHeroX
            heroOriginY: mainWindow.npHeroY
            heroOriginSize: mainWindow.npHeroSize
            hasHeroOrigin: mainWindow.npHasHeroOrigin
            onCloseRequested: mainWindow.closeNowPlayingWithHero()
            onOpenBookletRequested: bookletLightbox.open(appController.playingBookletPages, 0)
        }

        // Local Library Album Metadata & HD Cover Editor Modal (TagLib 2.0 Lossless Write-Back)
        AlbumMetadataEditor {
            id: albumMetadataEditor
            anchors.fill: parent
            z: 68
            themeSpec: mainWindow.activeTheme
            opened: mainWindow.localEditorOpen
            onCloseRequested: {
                mainWindow.localEditorOpen = false
                shortcutHost.forceActiveFocus()
            }
        }

        // One-Click Batch Library Metadata & HD Cover Scraper Overlay
        BatchScraperOverlay {
            id: batchScraperOverlay
            anchors.fill: parent
            z: 68
            themeSpec: mainWindow.activeTheme
            opened: mainWindow.batchScraperOpen
            onCloseRequested: {
                mainWindow.batchScraperOpen = false
                shortcutHost.forceActiveFocus()
            }
        }

        // Physical CD Release Edition & Manual Tag / Cover Editor Overlay
        CdMetadataEditor {
            id: cdMetadataEditor
            anchors.fill: parent
            z: 68
            opened: mainWindow.cdEditorOpen
            onCloseRequested: {
                mainWindow.cdEditorOpen = false
                shortcutHost.forceActiveFocus()
            }
        }

        // Cinema Booklet Lightbox
        BookletLightbox {
            id: bookletLightbox
            anchors.fill: parent
            z: 70
        }

        // =====================================================================
        // 8-DIRECTION FRAMELESS WINDOW RESIZE HANDLES
        // =====================================================================
        Item {
            anchors.fill: parent
            visible: !mainWindow.isMaximized
            z: 100

            MouseArea {
                anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: 10; anchors.rightMargin: 10; height: 5
                cursorShape: Qt.SizeVerCursor
                onPressed: mainWindow.startSystemResize(Qt.TopEdge)
            }
            MouseArea {
                anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: 10; anchors.rightMargin: 10; height: 5
                cursorShape: Qt.SizeVerCursor
                onPressed: mainWindow.startSystemResize(Qt.BottomEdge)
            }
            MouseArea {
                anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                anchors.topMargin: 10; anchors.bottomMargin: 10; width: 5
                cursorShape: Qt.SizeHorCursor
                onPressed: mainWindow.startSystemResize(Qt.LeftEdge)
            }
            MouseArea {
                anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                anchors.topMargin: 10; anchors.bottomMargin: 10; width: 5
                cursorShape: Qt.SizeHorCursor
                onPressed: mainWindow.startSystemResize(Qt.RightEdge)
            }
            MouseArea {
                anchors.top: parent.top; anchors.left: parent.left; width: 10; height: 10
                cursorShape: Qt.SizeFDiagCursor
                onPressed: mainWindow.startSystemResize(Qt.TopEdge | Qt.LeftEdge)
            }
            MouseArea {
                anchors.top: parent.top; anchors.right: parent.right; width: 10; height: 10
                cursorShape: Qt.SizeBDiagCursor
                onPressed: mainWindow.startSystemResize(Qt.TopEdge | Qt.RightEdge)
            }
            MouseArea {
                anchors.bottom: parent.bottom; anchors.left: parent.left; width: 10; height: 10
                cursorShape: Qt.SizeBDiagCursor
                onPressed: mainWindow.startSystemResize(Qt.BottomEdge | Qt.LeftEdge)
            }
            MouseArea {
                anchors.bottom: parent.bottom; anchors.right: parent.right; width: 10; height: 10
                cursorShape: Qt.SizeFDiagCursor
                onPressed: mainWindow.startSystemResize(Qt.BottomEdge | Qt.RightEdge)
            }
        }
    }
}
