import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

// Local Library Album Metadata & HD Cover Editor Modal (z: 68)
// Mirrors & surpasses CdMetadataEditor for ALREADY-IMPORTED local albums:
//  - Multi-source online album search (全库联搜 | 网易云 | Apple Music | MusicBrainz)
//  - HD Cover Gallery horizontal strip (1200px thumbnails + resolution badge + local drag/drop)
//  - Album Title / Artist / Year + rapid Enter-to-next tracklist editor (discNumber & trackNumber)
//  - TagLib 2.0 lossless file write-back toggle bound to appController.writeTagsToFiles
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)
    property bool opened: false
    signal closeRequested()

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property color panelBg: themeSpec ? themeSpec.surfacePanel : "#F61B1D22"
    readonly property color cardInsetBg: lightSurface ? "#EFECE6" : "#121317"
    readonly property color controlBg: lightSurface ? "#0D191A1E" : "#14FFFFFF"
    readonly property color controlHoverBg: lightSurface ? "#18191A1E" : "#22FFFFFF"
    readonly property color accentPrimary: themeSpec ? themeSpec.accent : "#EAEAF0"
    readonly property color accentSoft: themeSpec ? themeSpec.accentSoft : "#8CC4FF"

    property string draftTitle: ""
    property string draftArtist: ""
    property string draftYear: ""
    property string pendingCoverUrl: ""
    property string previewCoverUrl: ""
    property var draftTrackTitles: []
    property string selectedSourceFilter: "all" // "all" | "netease" | "itunes" | "musicbrainz"
    property int selectedCoverIndex: -1

    visible: opacity > 0.005
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    function openForAlbum(albumId) {
        if (albumId > 0) {
            libraryMetaController.openAlbum(albumId)
        }
        loadFromController()
    }

    function loadFromController() {
        draftTitle = libraryMetaController.albumTitle || ""
        draftArtist = libraryMetaController.albumArtist || ""
        draftYear = libraryMetaController.albumYear > 0 ? String(libraryMetaController.albumYear) : ""
        pendingCoverUrl = ""
        previewCoverUrl = libraryMetaController.coverUrl || ""
        var src = libraryMetaController.editableTracks || []
        var titles = []
        for (var i = 0; i < src.length; ++i) {
            titles.push(src[i].title || "")
        }
        draftTrackTitles = titles
    }

    function buildSearchQuery() {
        var q = fuzzySearchField.text.trim()
        if (q !== "") return q
        var parts = []
        if (draftArtist.trim() !== "" && draftArtist.trim() !== "未知艺术家") parts.push(draftArtist.trim())
        if (draftTitle.trim() !== "") parts.push(draftTitle.trim())
        return parts.join(" ")
    }

    function triggerOnlineSearch() {
        var q = buildSearchQuery()
        if (q === "") return
        fuzzySearchField.text = q
        libraryMetaController.searchOnline(q, root.selectedSourceFilter)
    }

    function triggerCoverSearch() {
        var q = buildSearchQuery()
        if (q === "") return
        fuzzySearchField.text = q
        libraryMetaController.searchCovers(q)
    }

    function saveAndClose() {
        var yr = parseInt(draftYear, 10)
        if (isNaN(yr) || yr < 0) yr = 0
        var src = libraryMetaController.editableTracks || []
        var payload = []
        for (var i = 0; i < src.length; ++i) {
            var item = src[i]
            payload.push({
                trackId: item.trackId,
                discNumber: item.discNumber !== undefined ? item.discNumber : 1,
                trackNumber: item.trackNumber !== undefined ? item.trackNumber : (i + 1),
                title: (i < draftTrackTitles.length) ? draftTrackTitles[i] : (item.title || ""),
                artist: item.artist || draftArtist
            })
        }
        libraryMetaController.saveEdits(
            draftTitle,
            draftArtist,
            yr,
            payload,
            pendingCoverUrl,
            appController.writeTagsToFiles
        )
        root.closeRequested()
    }

    function sourceBadgeColor(sourceName) {
        if (sourceName === "网易云") return "#E05A5A"
        if (sourceName === "Apple Music") return "#E65C82"
        return root.lightSurface ? "#2B5B84" : "#8CC4FF"
    }

    readonly property bool hasMultipleDiscs: {
        var src = libraryMetaController.editableTracks || []
        if (src.length < 2) return false
        var firstDisc = src[0].discNumber !== undefined ? src[0].discNumber : 1
        for (var i = 1; i < src.length; ++i) {
            if ((src[i].discNumber !== undefined ? src[i].discNumber : 1) !== firstDisc) return true
        }
        return false
    }

    onOpenedChanged: {
        if (opened) {
            selectedCoverIndex = -1
            loadFromController()
            var q = ""
            if (draftArtist !== "" && draftArtist !== "未知艺术家" && draftTitle !== "") {
                q = draftArtist + " " + draftTitle
            } else {
                q = draftTitle
            }
            fuzzySearchField.text = q
        }
    }

    Connections {
        target: libraryMetaController
        function onAlbumLoadedChanged() {
            if (root.opened) {
                root.loadFromController()
            }
        }
    }

    FileDialog {
        id: coverFileDialog
        title: "选择本地专辑封面图片"
        nameFilters: ["图片文件 (*.jpg *.jpeg *.png *.webp *.bmp)", "所有文件 (*)"]
        onAccepted: {
            root.selectedCoverIndex = -1
            root.pendingCoverUrl = selectedFile.toString()
            root.previewCoverUrl = selectedFile.toString()
        }
    }

    // Dimmed backdrop click-to-dismiss
    Rectangle {
        anchors.fill: parent
        color: root.lightSurface ? "#5E191A1E" : "#A80B0C10"
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    // Soft elevation drop shadow behind modal card
    Item {
        anchors.centerIn: parent
        width: panelCard.width + 96
        height: panelCard.height + 96
        scale: panelCard.scale
        opacity: root.lightSurface ? 0.36 : 0.72

        Item {
            id: cardShadowStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 16
                width: panelCard.width
                height: panelCard.height
                radius: 14
                color: root.themeSpec ? root.themeSpec.shadowColor : "#A8000000"
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: cardShadowStage
            blurEnabled: true
            blurMax: 44
            blur: 0.85
        }
    }

    // Main Modal Card
    Rectangle {
        id: panelCard
        anchors.centerIn: parent
        width: Math.min(parent.width - 36, 780)
        height: Math.min(parent.height - 40, 740)
        radius: 14
        color: root.panelBg
        border.width: 1
        border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#28FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        // 1px top specular bevel
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.topMargin: 1
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            height: 1
            color: root.lightSurface ? "#CCFFFFFF" : "#22FFFFFF"
        }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            // =================================================================
            // HEADER
            // =================================================================
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon {
                    name: "edit-tag"
                    size: 17
                    color: root.lightSurface ? root.accentPrimary : root.accentSoft
                }

                Column {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "编辑专辑标签与高清封面"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                        font.family: Theme.fontFamily
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: (libraryMetaController.editableTracks ? libraryMetaController.editableTracks.length : 0) + " 首音轨" +
                              (libraryMetaController.statusMessage !== "" ? ("  ·  " + libraryMetaController.statusMessage) : "")
                        color: root.themeSpec ? root.themeSpec.textMuted : "#767680"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        width: parent.width
                    }
                }

                // Close button
                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: closeM.containsMouse ? root.controlHoverBg : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "win-close"
                        size: 12
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#B8B8C0"
                    }
                    MouseArea {
                        id: closeM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }
            }

            // =================================================================
            // MULTI-SOURCE ONLINE ALBUM SEARCH (全库联搜 | 网易云 | Apple Music | MusicBrainz)
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: searchPanelCol.implicitHeight + 18
                radius: 10
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1AFFFFFF"

                ColumnLayout {
                    id: searchPanelCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 9
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        TextField {
                            id: fuzzySearchField
                            Layout.fillWidth: true
                            implicitHeight: 32
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                            placeholderText: "在线联搜专辑或歌手（如：宇多田光 First Love）..."
                            placeholderTextColor: root.themeSpec ? root.themeSpec.textMuted : "#666872"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            onAccepted: root.triggerOnlineSearch()
                            background: Rectangle {
                                radius: 7
                                color: root.lightSurface ? "#FFFFFF" : "#180E0F12"
                                border.width: 1
                                border.color: fuzzySearchField.activeFocus
                                              ? Theme.withAlpha(root.accentSoft, 0.72)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF")
                            }
                        }

                        // Search Albums button
                        Rectangle {
                            width: 72
                            height: 32
                            radius: 7
                            color: root.lightSurface
                                   ? (searchBtnM.containsMouse ? "#2B2D35" : "#191A1E")
                                   : (searchBtnM.containsMouse ? "#FFFFFF" : "#E8E8EE")
                            opacity: libraryMetaController.isSearching ? 0.65 : 1.0

                            Row {
                                anchors.centerIn: parent
                                spacing: 5
                                SvgIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "search"
                                    size: 12
                                    color: root.lightSurface ? "#FFFFFF" : "#141416"
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: libraryMetaController.isSearching ? "..." : "搜索"
                                    color: root.lightSurface ? "#FFFFFF" : "#141416"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: searchBtnM
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !libraryMetaController.isSearching
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.triggerOnlineSearch()
                            }
                        }

                        // Search HD Covers button
                        Rectangle {
                            height: 32
                            width: hdCoverBtnRow.implicitWidth + 18
                            radius: 7
                            color: hdCoverBtnM.containsMouse ? root.controlHoverBg : root.controlBg
                            border.width: 1
                            border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF"

                            Row {
                                id: hdCoverBtnRow
                                anchors.centerIn: parent
                                spacing: 5
                                SvgIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "palette"
                                    size: 12
                                    color: root.lightSurface ? root.accentPrimary : root.accentSoft
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "搜索高清封面"
                                    color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8EE"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                }
                            }

                            MouseArea {
                                id: hdCoverBtnM
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.triggerCoverSearch()
                            }
                        }
                    }

                    // Source Filter Pills + Live Search Status
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: [
                                { id: "all",         label: "全库联搜" },
                                { id: "netease",     label: "网易云" },
                                { id: "itunes",      label: "Apple Music" },
                                { id: "musicbrainz", label: "MusicBrainz" }
                            ]
                            Rectangle {
                                required property var modelData
                                readonly property bool active: root.selectedSourceFilter === modelData.id
                                height: 22
                                width: srcLbl.implicitWidth + 14
                                radius: 11
                                color: active
                                       ? Theme.withAlpha(root.accentSoft, root.lightSurface ? 0.18 : 0.24)
                                       : (srcM.containsMouse ? root.controlHoverBg : root.controlBg)
                                border.width: 1
                                border.color: active
                                              ? Theme.withAlpha(root.accentSoft, 0.65)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")

                                Text {
                                    id: srcLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: active
                                           ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                           : (root.themeSpec ? root.themeSpec.textSecondary : "#9E9EA8")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    font.weight: active ? Font.DemiBold : Font.Normal
                                }

                                MouseArea {
                                    id: srcM
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.selectedSourceFilter = modelData.id
                                        if (fuzzySearchField.text.trim() !== "") {
                                            root.triggerOnlineSearch()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: libraryMetaController.searchStatusText
                            color: root.lightSurface ? root.accentPrimary : "#88A8CC"
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }

                    // Horizontal Online Album Search Result Cards
                    ListView {
                        visible: libraryMetaController.searchResults && libraryMetaController.searchResults.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 62
                        orientation: ListView.Horizontal
                        spacing: 8
                        clip: true
                        model: libraryMetaController.searchResults

                        delegate: Rectangle {
                            required property int index
                            required property var modelData
                            readonly property int itemIdx: modelData.index !== undefined ? modelData.index : index
                            readonly property bool exactTrackMatch: modelData.totalTrackCount > 0 &&
                                                                    libraryMetaController.editableTracks &&
                                                                    modelData.totalTrackCount === libraryMetaController.editableTracks.length
                            width: Math.max(196, Math.min(276, resRow.implicitWidth + 20))
                            height: 58
                            radius: 8
                            color: resM.containsMouse
                                   ? root.controlHoverBg
                                   : (root.lightSurface ? "#FFFFFF" : "#140D0E12")
                            border.width: 1
                            border.color: exactTrackMatch
                                          ? "#6644C98C"
                                          : (resM.containsMouse
                                             ? (root.themeSpec ? root.themeSpec.borderHighlight : "#42FFFFFF")
                                             : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF"))

                            RowLayout {
                                id: resRow
                                anchors.fill: parent
                                anchors.margins: 7
                                spacing: 8

                                RoundedCoverArt {
                                    themeSpec: root.themeSpec
                                    Layout.preferredWidth: 42
                                    Layout.preferredHeight: 42
                                    sourceUrl: modelData.coverUrl || ""
                                    radius: 5
                                    fallbackIconSize: 16
                                    decodeSize: 128
                                }

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Row {
                                        width: parent.width
                                        spacing: 5

                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            height: 15
                                            width: badgeTxt.implicitWidth + 8
                                            radius: 4
                                            color: Theme.withAlpha(root.sourceBadgeColor(modelData.sourceName || ""), 0.18)
                                            Text {
                                                id: badgeTxt
                                                anchors.centerIn: parent
                                                text: modelData.sourceName || "在线"
                                                color: root.sourceBadgeColor(modelData.sourceName || "")
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 9
                                                font.weight: Font.DemiBold
                                            }
                                        }

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: Math.max(60, parent.width - badgeTxt.implicitWidth - 14)
                                            text: modelData.title || ""
                                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                        }
                                    }

                                    Text {
                                        width: parent.width
                                        text: {
                                            var p = []
                                            if (modelData.artist) p.push(modelData.artist)
                                            if (modelData.year > 0) p.push(modelData.year)
                                            if (modelData.totalTrackCount > 0) p.push(modelData.totalTrackCount + "曲")
                                            if (exactTrackMatch) p.push("曲数一致")
                                            return p.join(" · ")
                                        }
                                        color: exactTrackMatch
                                               ? (root.lightSurface ? "#1F8A5B" : "#7EE8C0")
                                               : (root.themeSpec ? root.themeSpec.textSecondary : "#8E909B")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            MouseArea {
                                id: resM
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: libraryMetaController.applySearchResult(itemIdx)
                            }
                        }
                    }

                    // =========================================================
                    // HD COVER GALLERY HORIZONTAL STRIP (1200px thumbnails + resolution badge)
                    // =========================================================
                    ColumnLayout {
                        visible: libraryMetaController.coverResults && libraryMetaController.coverResults.length > 0
                        Layout.fillWidth: true
                        spacing: 5

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "高清封面画廊（点击立即选用）"
                                color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA4"
                                font.family: Theme.fontFamily
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: libraryMetaController.coverResults.length + " 张候选封面"
                                color: root.themeSpec ? root.themeSpec.textMuted : "#747680"
                                font.family: Theme.fontFamily
                                font.pixelSize: 10
                                font.features: ({ "tnum": 1 })
                            }
                        }

                        ListView {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 92
                            orientation: ListView.Horizontal
                            spacing: 8
                            clip: true
                            model: libraryMetaController.coverResults

                            delegate: Item {
                                id: covCard
                                required property int index
                                required property var modelData
                                readonly property int covIdx: modelData.index !== undefined ? modelData.index : index
                                readonly property bool isChosen: root.selectedCoverIndex === covIdx
                                width: 88
                                height: 88

                                Rectangle {
                                    anchors.fill: parent
                                    radius: 8
                                    color: root.lightSurface ? "#E4DFD6" : "#22242C"
                                    border.width: covCard.isChosen ? 2 : 1
                                    border.color: covCard.isChosen
                                                  ? root.accentSoft
                                                  : (covM.containsMouse
                                                     ? (root.themeSpec ? root.themeSpec.borderHighlight : "#44FFFFFF")
                                                     : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF"))

                                    RoundedCoverArt {
                                        anchors.fill: parent
                                        anchors.margins: covCard.isChosen ? 2 : 1
                                        themeSpec: root.themeSpec
                                        sourceUrl: modelData.coverUrl || ""
                                        radius: 6
                                        fallbackIconSize: 20
                                        decodeSize: 256
                                    }

                                    // Resolution badge pill (e.g. 1200×1200)
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 4
                                        height: 16
                                        width: Math.min(parent.width - 8, resTagTxt.implicitWidth + 8)
                                        radius: 4
                                        color: "#CC121318"

                                        Text {
                                            id: resTagTxt
                                            anchors.centerIn: parent
                                            text: modelData.resolutionText || "HD"
                                            color: "#F2F2F7"
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 9
                                            font.weight: Font.Medium
                                            font.features: ({ "tnum": 1 })
                                            elide: Text.ElideRight
                                        }
                                    }

                                    // Source dot top-right
                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.right: parent.right
                                        anchors.margins: 5
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: root.sourceBadgeColor(modelData.sourceName || "")
                                        border.width: 1
                                        border.color: "#AA000000"
                                    }

                                    MouseArea {
                                        id: covM
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.selectedCoverIndex = covCard.covIdx
                                            root.pendingCoverUrl = ""
                                            root.previewCoverUrl = modelData.coverUrl || ""
                                            libraryMetaController.applyCoverResult(covCard.covIdx)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // =================================================================
            // COVER DROP-AREA + ALBUM METADATA FORM (Title / Artist / Year)
            // =================================================================
            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    id: coverDropBox
                    Layout.preferredWidth: 112
                    Layout.preferredHeight: 112
                    radius: 8
                    color: root.lightSurface ? "#E4DFD6" : "#24262E"
                    border.width: coverDropArea.containsDrag ? 2 : 1
                    border.color: coverDropArea.containsDrag
                                  ? root.accentSoft
                                  : (root.themeSpec ? root.themeSpec.borderHighlight : "#24FFFFFF")
                    clip: true

                    RoundedCoverArt {
                        anchors.fill: parent
                        themeSpec: root.themeSpec
                        sourceUrl: root.previewCoverUrl
                        radius: 7
                        fallbackIcon: "music-note"
                        fallbackIconSize: 28
                        decodeSize: 384
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 22
                        color: "#B8101116"
                        Text {
                            anchors.centerIn: parent
                            text: coverDropArea.containsDrag ? "松开替换封面" : "点击或拖拽换图"
                            color: "#ECECF2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 9
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: coverFileDialog.open()
                    }

                    DropArea {
                        id: coverDropArea
                        anchors.fill: parent
                        onDropped: function(drop) {
                            if (drop.hasUrls && drop.urls.length > 0) {
                                root.selectedCoverIndex = -1
                                root.pendingCoverUrl = drop.urls[0].toString()
                                root.previewCoverUrl = drop.urls[0].toString()
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            text: "专辑"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E96"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            Layout.preferredWidth: 32
                        }
                        TextField {
                            id: albumTitleField
                            Layout.fillWidth: true
                            implicitHeight: 32
                            text: root.draftTitle
                            onTextEdited: root.draftTitle = text
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                            placeholderText: "输入专辑名称"
                            placeholderTextColor: root.themeSpec ? root.themeSpec.textMuted : "#5E5E68"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: root.cardInsetBg
                                border.width: 1
                                border.color: albumTitleField.activeFocus
                                              ? Theme.withAlpha(root.accentSoft, 0.72)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF")
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            text: "歌手"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E96"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            Layout.preferredWidth: 32
                        }
                        TextField {
                            id: albumArtistField
                            Layout.fillWidth: true
                            implicitHeight: 32
                            text: root.draftArtist
                            onTextEdited: root.draftArtist = text
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                            placeholderText: "输入艺术家名称"
                            placeholderTextColor: root.themeSpec ? root.themeSpec.textMuted : "#5E5E68"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: root.cardInsetBg
                                border.width: 1
                                border.color: albumArtistField.activeFocus
                                              ? Theme.withAlpha(root.accentSoft, 0.72)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF")
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            text: "年份"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E96"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            Layout.preferredWidth: 32
                        }
                        TextField {
                            id: albumYearField
                            Layout.preferredWidth: 92
                            implicitHeight: 32
                            text: root.draftYear
                            onTextEdited: root.draftYear = text
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                            placeholderText: "2024"
                            placeholderTextColor: root.themeSpec ? root.themeSpec.textMuted : "#5E5E68"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: root.cardInsetBg
                                border.width: 1
                                border.color: albumYearField.activeFocus
                                              ? Theme.withAlpha(root.accentSoft, 0.72)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF")
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: "按 Enter 快速切换下一曲"
                            color: root.themeSpec ? root.themeSpec.textMuted : "#6C6E78"
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                        }
                    }
                }
            }

            // =================================================================
            // TRACKLIST RAPID ENTER-TO-NEXT EDITOR (discNumber & trackNumber)
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 9
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"

                ListView {
                    id: trackEditList
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    spacing: 5
                    model: libraryMetaController.editableTracks
                    boundsBehavior: Flickable.StopAtBounds

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: RowLayout {
                        id: editTrackRow
                        required property int index
                        required property var modelData
                        width: trackEditList.width - 6
                        height: 30
                        spacing: 8

                        function focusInput() {
                            trackInput.forceActiveFocus()
                            trackInput.selectAll()
                        }

                        readonly property int discNum: modelData.discNumber !== undefined ? modelData.discNumber : 1
                        readonly property int trackNum: modelData.trackNumber > 0 ? modelData.trackNumber : (index + 1)

                        Text {
                            Layout.preferredWidth: root.hasMultipleDiscs ? 44 : 26
                            horizontalAlignment: Text.AlignRight
                            text: root.hasMultipleDiscs
                                  ? ("D" + editTrackRow.discNum + "·" + editTrackRow.trackNum.toString().padStart(2, "0"))
                                  : editTrackRow.trackNum.toString().padStart(2, "0")
                            color: root.themeSpec ? root.themeSpec.textMuted : "#7C7E88"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }

                        TextField {
                            id: trackInput
                            Layout.fillWidth: true
                            implicitHeight: 28
                            text: (editTrackRow.index < root.draftTrackTitles.length)
                                  ? root.draftTrackTitles[editTrackRow.index]
                                  : (modelData.title || "")
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            onTextEdited: {
                                var copy = root.draftTrackTitles.slice()
                                copy[editTrackRow.index] = text
                                root.draftTrackTitles = copy
                            }
                            onAccepted: {
                                var nextIdx = editTrackRow.index + 1
                                if (nextIdx < trackEditList.count) {
                                    trackEditList.positionViewAtIndex(nextIdx, ListView.Contain)
                                    Qt.callLater(function() {
                                        var nextItem = trackEditList.itemAtIndex(nextIdx)
                                        if (nextItem && nextItem.focusInput) {
                                            nextItem.focusInput()
                                        }
                                    })
                                } else {
                                    root.saveAndClose()
                                }
                            }
                            background: Rectangle {
                                radius: 6
                                color: trackInput.activeFocus
                                       ? (root.lightSurface ? "#FFFFFF" : "#1EFFFFFF")
                                       : (root.lightSurface ? "#88FFFFFF" : "#0DFFFFFF")
                                border.width: 1
                                border.color: trackInput.activeFocus
                                              ? Theme.withAlpha(root.accentSoft, 0.72)
                                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")
                            }
                        }

                        Text {
                            Layout.preferredWidth: 38
                            horizontalAlignment: Text.AlignRight
                            text: modelData.durationText || ""
                            color: root.themeSpec ? root.themeSpec.textMuted : "#767882"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }

            // =================================================================
            // FOOTER: TagLib 2.0 File Write-Back Checkbox + Cancel / Save
            // =================================================================
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Checkbox: 同时安全无损回写至本地音频文件 (TagLib 2.0)
                Item {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(24, editorWriteCbRow.implicitHeight)

                    Row {
                        id: editorWriteCbRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16
                            height: 16
                            radius: 4
                            color: appController.writeTagsToFiles
                                   ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                   : "transparent"
                            border.width: 1.5
                            border.color: appController.writeTagsToFiles
                                          ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                          : (root.themeSpec ? root.themeSpec.borderHighlight : "#44FFFFFF")

                            // Crisp geometric checkmark
                            Canvas {
                                anchors.fill: parent
                                visible: appController.writeTagsToFiles
                                onVisibleChanged: if (visible) requestPaint()
                                onPaint: {
                                    var ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.strokeStyle = root.lightSurface ? "#FFFFFF" : "#121317"
                                    ctx.lineWidth = 2.0
                                    ctx.lineCap = "round"
                                    ctx.lineJoin = "round"
                                    ctx.beginPath()
                                    ctx.moveTo(3.8, 8.2)
                                    ctx.lineTo(6.8, 11.2)
                                    ctx.lineTo(12.2, 4.8)
                                    ctx.stroke()
                                }
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "同时安全无损回写至本地音频文件 (TagLib 2.0)"
                            color: appController.writeTagsToFiles
                                   ? (root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2")
                                   : (root.themeSpec ? root.themeSpec.textSecondary : "#8E909A")
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appController.writeTagsToFiles = !appController.writeTagsToFiles
                    }
                }

                Rectangle {
                    width: 76
                    height: 32
                    radius: 8
                    color: cancelBtnM.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF"
                    Text {
                        anchors.centerIn: parent
                        text: "取消"
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#D6D6DC"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: cancelBtnM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }

                Rectangle {
                    width: 112
                    height: 32
                    radius: 8
                    color: root.lightSurface
                           ? (saveBtnM.containsMouse ? "#2B2D35" : "#191A1E")
                           : (saveBtnM.containsMouse ? "#FFFFFF" : "#EBEBF0")
                    opacity: libraryMetaController.isWritingTags ? 0.65 : 1.0
                    Text {
                        anchors.centerIn: parent
                        text: libraryMetaController.isWritingTags ? "写入中..." : "保存并应用"
                        color: root.lightSurface ? "#FFFFFF" : "#141416"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        id: saveBtnM
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !libraryMetaController.isWritingTags
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.saveAndClose()
                    }
                }
            }
        }
    }
}
