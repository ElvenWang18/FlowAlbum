import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts

// Physical CD Release Edition Switcher, Multi-Source Fuzzy Album Search (网易云 / Apple Music / MusicBrainz),
// Multi-CD Disc Matcher (DISC 1 / DISC 2 ...), and Manual Tag / Cover Editor Overlay (z: 68).
Item {
    id: root

    property bool opened: false
    signal closeRequested()

    property string draftTitle: ""
    property string draftArtist: ""
    property string draftYear: ""
    property string draftDiscNum: "1"
    property string draftDiscTotal: "1"
    property url pendingCoverUrl: ""
    property string previewCoverUrl: ""
    property var draftTrackTitles: []
    property string selectedSourceFilter: "all" // "all" | "netease" | "itunes" | "musicbrainz"

    visible: opacity > 0.005
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    function loadFromController() {
        draftTitle = cdController.albumTitle
        draftArtist = cdController.albumArtist
        draftYear = cdController.albumYear > 0 ? String(cdController.albumYear) : ""
        draftDiscNum = String(cdController.discNumber)
        draftDiscTotal = String(cdController.discTotal)
        pendingCoverUrl = ""
        previewCoverUrl = cdController.coverUrl
        var src = cdController.editableTracks
        var titles = []
        for (var i = 0; i < src.length; ++i) {
            titles.push(src[i].title)
        }
        draftTrackTitles = titles
    }

    function saveAndClose() {
        var yr = parseInt(draftYear, 10)
        if (isNaN(yr)) yr = 0
        var dn = parseInt(draftDiscNum, 10)
        if (isNaN(dn) || dn < 1) dn = 1
        var dt = parseInt(draftDiscTotal, 10)
        if (isNaN(dt) || dt < dn) dt = dn
        cdController.applyMetadataEdits(draftTitle, draftArtist, yr, dn, dt, draftTrackTitles, pendingCoverUrl)
        root.closeRequested()
    }

    function triggerFuzzySearch() {
        var q = fuzzySearchField.text.trim()
        if (q.length === 0) return
        cdController.searchOnline(q, root.selectedSourceFilter)
    }

    function sourceBadgeColor(sourceName) {
        if (sourceName === "网易云") return "#E66A6A"
        if (sourceName === "Apple Music") return "#F47290"
        return "#8CC4FF"
    }

    onOpenedChanged: {
        if (opened) {
            loadFromController()
            // Pre-fill search hint if album is currently generic "实体音频 CD"
            if (fuzzySearchField.text.trim() === "" &&
                cdController.albumTitle !== "" &&
                cdController.albumTitle !== "实体音频 CD") {
                fuzzySearchField.text = (cdController.albumArtist !== "" && cdController.albumArtist !== "未知艺术家")
                                        ? (cdController.albumArtist + " " + cdController.albumTitle)
                                        : cdController.albumTitle
            }
        }
    }

    Connections {
        target: cdController
        function onMetadataChanged() {
            if (root.opened) {
                root.loadFromController()
            }
        }
    }

    FileDialog {
        id: coverFileDialog
        title: "选择专辑封面图片"
        nameFilters: ["图片文件 (*.jpg *.jpeg *.png *.webp *.bmp)", "所有文件 (*)"]
        onAccepted: {
            root.pendingCoverUrl = selectedFile
            root.previewCoverUrl = selectedFile.toString()
        }
    }

    // Dimmed backdrop click-to-dismiss
    Rectangle {
        anchors.fill: parent
        color: "#A80E0F12"
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    // Modal Editor Card
    Rectangle {
        id: panelCard
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 720)
        height: Math.min(parent.height - 48, 720)
        radius: 14
        color: "#F61D1E23"
        border.width: 1
        border.color: "#28FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent } // Absorb background clicks

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            // Header bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon { name: "edit-tag"; size: 17; color: "#8CC4FF" }

                Column {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "版本检索与多碟标签"
                        color: "#F5F5F7"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: "DiscID: " + (cdController.discId !== "" ? cdController.discId : "—") +
                              "  ·  当前光盘 " + cdController.trackCount + " 首音轨"
                        color: "#767680"
                        font.pixelSize: 10
                        font.family: "Consolas"
                    }
                }

                // DiscID Online refresh button
                Rectangle {
                    height: 28
                    radius: 7
                    implicitWidth: refreshRow.implicitWidth + 16
                    color: refreshM.containsMouse ? "#20FFFFFF" : "#12FFFFFF"
                    border.width: 1
                    border.color: "#20FFFFFF"

                    Row {
                        id: refreshRow
                        anchors.centerIn: parent
                        spacing: 6
                        SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "refresh"; size: 12; color: "#D6D6DC" }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: cdController.isLoadingMetadata ? "查询中..." : "按 DiscID 重查"
                            color: "#D6D6DC"
                            font.pixelSize: 11
                        }
                    }

                    MouseArea {
                        id: refreshM
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !cdController.isLoadingMetadata
                        cursorShape: Qt.PointingHandCursor
                        onClicked: cdController.refreshMetadataOnline()
                    }
                }

                // Close icon
                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: closeM.containsMouse ? "#1EFFFFFF" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 12; color: "#B8B8C0" }
                    MouseArea { id: closeM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() }
                }
            }

            // =================================================================
            // MULTI-SOURCE FUZZY ALBUM SEARCH (网易云 / Apple Music / MusicBrainz)
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: searchPanelCol.implicitHeight + 18
                radius: 10
                color: "#10FFFFFF"
                border.width: 1
                border.color: "#1AFFFFFF"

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
                            color: "#F5F5F7"
                            placeholderText: "模糊搜索专辑或歌手（如：苏打绿 秋故事）..."
                            placeholderTextColor: "#666872"
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            onAccepted: root.triggerFuzzySearch()
                            background: Rectangle {
                                radius: 7
                                color: "#140E0F12"
                                border.width: 1
                                border.color: fuzzySearchField.activeFocus ? "#788CC4FF" : "#22FFFFFF"
                            }
                        }

                        Rectangle {
                            width: 68
                            height: 32
                            radius: 7
                            color: searchBtnM.containsMouse ? "#FFFFFF" : "#E8E8EE"
                            opacity: cdController.isSearchingOnline ? 0.65 : 1.0

                            Row {
                                anchors.centerIn: parent
                                spacing: 5
                                SvgIcon { anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 12; color: "#141416" }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: cdController.isSearchingOnline ? "..." : "搜索"
                                    color: "#141416"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: searchBtnM
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !cdController.isSearchingOnline
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.triggerFuzzySearch()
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
                                color: active ? "#288CC4FF" : (srcM.containsMouse ? "#16FFFFFF" : "#0CFFFFFF")
                                border.width: 1
                                border.color: active ? "#688CC4FF" : "#18FFFFFF"

                                Text {
                                    id: srcLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: active ? "#FFFFFF" : "#9E9EA8"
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
                                            root.triggerFuzzySearch()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: cdController.searchStatusText
                            color: "#88A8CC"
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }

                    // Horizontal Fuzzy Search Results Strip
                    ListView {
                        visible: cdController.searchResults.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 62
                        orientation: ListView.Horizontal
                        spacing: 8
                        clip: true
                        model: cdController.searchResults

                        delegate: Rectangle {
                            required property var modelData
                            width: Math.max(176, Math.min(258, resCol.implicitWidth + 24))
                            height: 58
                            radius: 8
                            color: resM.containsMouse ? "#20FFFFFF" : "#120D0E12"
                            border.width: 1
                            border.color: modelData.exactCountMatch
                                          ? "#666EE7B7"
                                          : (resM.containsMouse ? "#42FFFFFF" : "#1CFFFFFF")

                            Column {
                                id: resCol
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 3

                                Row {
                                    width: parent.width
                                    spacing: 5

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 15
                                        width: badgeTxt.implicitWidth + 8
                                        radius: 4
                                        color: Qt.rgba(Qt.color(root.sourceBadgeColor(modelData.sourceName)).r,
                                                       Qt.color(root.sourceBadgeColor(modelData.sourceName)).g,
                                                       Qt.color(root.sourceBadgeColor(modelData.sourceName)).b, 0.22)
                                        Text {
                                            id: badgeTxt
                                            anchors.centerIn: parent
                                            text: modelData.sourceName
                                            color: root.sourceBadgeColor(modelData.sourceName)
                                            font.pixelSize: 9
                                            font.weight: Font.DemiBold
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.max(60, parent.width - badgeTxt.implicitWidth - 14)
                                        text: modelData.title
                                        color: "#F2F2F7"
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: {
                                        var p = []
                                        if (modelData.artist !== "") p.push(modelData.artist)
                                        if (modelData.year > 0) p.push(modelData.year)
                                        if (modelData.totalTrackCount > 0) p.push(modelData.totalTrackCount + "曲")
                                        if (modelData.exactCountMatch) p.push("曲数一致")
                                        else if (modelData.likelyMultiDisc) p.push("含多碟")
                                        return p.join(" · ")
                                    }
                                    color: modelData.exactCountMatch ? "#7EE8C0" : "#8E909B"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: resM
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cdController.applySearchResult(modelData.index)
                            }
                        }
                    }
                }
            }

            // Multi-CD Disc Switcher Strip (appears automatically when matched album has 2+ discs!)
            RowLayout {
                visible: cdController.availableDiscs.length > 1
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "多碟选择"
                    color: "#8E8E96"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Row {
                    spacing: 6
                    Repeater {
                        model: cdController.availableDiscs
                        Rectangle {
                            required property var modelData
                            readonly property bool sel: Boolean(modelData.selected)
                            height: 26
                            width: discChipRow.implicitWidth + 18
                            radius: 13
                            color: sel ? "#2A8CC4FF" : (dcM.containsMouse ? "#18FFFFFF" : "#10FFFFFF")
                            border.width: 1
                            border.color: sel ? "#788CC4FF" : (modelData.matchesToc ? "#486EE7B7" : "#1EFFFFFF")

                            Row {
                                id: discChipRow
                                anchors.centerIn: parent
                                spacing: 5

                                Rectangle {
                                    visible: Boolean(modelData.matchesToc)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 5; height: 5; radius: 2.5
                                    color: "#6EE7B7"
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "DISC " + modelData.discNumber + " · " + modelData.trackCount + " 首"
                                    color: sel ? "#FFFFFF" : "#C4C6D0"
                                    font.pixelSize: 11
                                    font.weight: sel ? Font.DemiBold : Font.Normal
                                    font.features: ({ "tnum": 1 })
                                }
                            }

                            MouseArea {
                                id: dcM
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cdController.selectAvailableDisc(modelData.index)
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }
            }

            // MusicBrainz DiscID Edition Switcher Strip (when DiscID returned multiple pressings)
            ColumnLayout {
                visible: cdController.candidates.length > 1
                Layout.fillWidth: true
                spacing: 5

                Text {
                    text: "DiscID 匹配版本"
                    color: "#8E8E96"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    orientation: ListView.Horizontal
                    spacing: 8
                    clip: true
                    model: cdController.candidates

                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool sel: Boolean(modelData.selected)
                        width: Math.max(144, Math.min(230, candCol.implicitWidth + 22))
                        height: 44
                        radius: 8
                        color: sel ? "#268CC4FF" : (candM.containsMouse ? "#18FFFFFF" : "#10FFFFFF")
                        border.width: 1
                        border.color: sel ? "#788CC4FF" : "#1CFFFFFF"

                        Column {
                            id: candCol
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 2

                            Text {
                                width: parent.width
                                text: modelData.title
                                color: sel ? "#FFFFFF" : "#DCDCE4"
                                font.pixelSize: 11
                                font.weight: sel ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Text {
                                width: parent.width
                                text: {
                                    var parts = []
                                    if (modelData.year > 0) parts.push(modelData.year)
                                    if (modelData.country !== "") parts.push(modelData.country)
                                    if (modelData.label !== "") parts.push(modelData.label)
                                    return parts.length > 0 ? parts.join(" · ") : modelData.artist
                                }
                                color: sel ? "#B8DBFF" : "#868690"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: candM
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cdController.selectReleaseCandidate(modelData.index)
                        }
                    }
                }
            }

            // Cover DropArea + Album Metadata Form (Title / Artist / Year + Multi-CD Disc N/Total)
            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    id: coverDropBox
                    Layout.preferredWidth: 110
                    Layout.preferredHeight: 110
                    radius: 8
                    color: "#24262E"
                    border.width: coverDropArea.containsDrag ? 2 : 1
                    border.color: coverDropArea.containsDrag ? "#8CC4FF" : "#24FFFFFF"
                    clip: true

                    Image {
                        anchors.fill: parent
                        source: root.previewCoverUrl
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: false
                        cache: false
                        smooth: true
                        mipmap: true
                        visible: root.previewCoverUrl !== ""
                    }

                    SvgIcon {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -8
                        name: "disc"
                        size: 30
                        color: "#52FFFFFF"
                        visible: root.previewCoverUrl === ""
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 22
                        color: "#B4101116"
                        Text {
                            anchors.centerIn: parent
                            text: coverDropArea.containsDrag ? "松开替换" : "点击或拖拽换图"
                            color: "#ECECF2"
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
                                root.pendingCoverUrl = drop.urls[0]
                                root.previewCoverUrl = drop.urls[0].toString()
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 7

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "专辑"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 32 }
                        TextField {
                            id: albumTitleField
                            Layout.fillWidth: true
                            implicitHeight: 30
                            text: root.draftTitle
                            onTextEdited: root.draftTitle = text
                            color: "#F5F5F7"
                            placeholderText: "输入专辑名称"
                            placeholderTextColor: "#5E5E68"
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: "#14FFFFFF"
                                border.width: 1
                                border.color: albumTitleField.activeFocus ? "#708CC4FF" : "#1CFFFFFF"
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "歌手"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 32 }
                        TextField {
                            id: albumArtistField
                            Layout.fillWidth: true
                            implicitHeight: 30
                            text: root.draftArtist
                            onTextEdited: root.draftArtist = text
                            color: "#F5F5F7"
                            placeholderText: "输入艺术家名称"
                            placeholderTextColor: "#5E5E68"
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: "#14FFFFFF"
                                border.width: 1
                                border.color: albumArtistField.activeFocus ? "#708CC4FF" : "#1CFFFFFF"
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "年份"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 32 }
                        TextField {
                            id: albumYearField
                            Layout.preferredWidth: 84
                            implicitHeight: 30
                            text: root.draftYear
                            onTextEdited: root.draftYear = text
                            color: "#F5F5F7"
                            placeholderText: "2024"
                            placeholderTextColor: "#5E5E68"
                            font.pixelSize: 12
                            leftPadding: 10
                            rightPadding: 10
                            background: Rectangle {
                                radius: 7
                                color: "#14FFFFFF"
                                border.width: 1
                                border.color: albumYearField.activeFocus ? "#708CC4FF" : "#1CFFFFFF"
                            }
                        }

                        Item { width: 8 }

                        Text { text: "碟号"; color: "#8E8E96"; font.pixelSize: 12 }
                        TextField {
                            id: discNumField
                            Layout.preferredWidth: 44
                            implicitHeight: 30
                            horizontalAlignment: Text.AlignHCenter
                            text: root.draftDiscNum
                            onTextEdited: root.draftDiscNum = text
                            color: "#F5F5F7"
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                            background: Rectangle {
                                radius: 7
                                color: "#14FFFFFF"
                                border.width: 1
                                border.color: discNumField.activeFocus ? "#708CC4FF" : "#1CFFFFFF"
                            }
                        }
                        Text { text: "/"; color: "#6E707A"; font.pixelSize: 12 }
                        TextField {
                            id: discTotalField
                            Layout.preferredWidth: 44
                            implicitHeight: 30
                            horizontalAlignment: Text.AlignHCenter
                            text: root.draftDiscTotal
                            onTextEdited: root.draftDiscTotal = text
                            color: "#F5F5F7"
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                            background: Rectangle {
                                radius: 7
                                color: "#14FFFFFF"
                                border.width: 1
                                border.color: discTotalField.activeFocus ? "#708CC4FF" : "#1CFFFFFF"
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }
                }
            }

            // Tracklist Rapid Enter-to-Next Editor
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 9
                color: "#0CFFFFFF"
                border.width: 1
                border.color: "#16FFFFFF"

                ListView {
                    id: trackEditList
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    spacing: 5
                    model: cdController.editableTracks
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

                        Text {
                            Layout.preferredWidth: 24
                            horizontalAlignment: Text.AlignRight
                            text: modelData.trackNumber.toString().padStart(2, "0")
                            color: "#7C7E88"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }

                        TextField {
                            id: trackInput
                            Layout.fillWidth: true
                            implicitHeight: 28
                            text: (editTrackRow.index < root.draftTrackTitles.length)
                                  ? root.draftTrackTitles[editTrackRow.index]
                                  : modelData.title
                            color: "#F2F2F7"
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
                                color: trackInput.activeFocus ? "#1EFFFFFF" : "#10FFFFFF"
                                border.width: 1
                                border.color: trackInput.activeFocus ? "#708CC4FF" : "#18FFFFFF"
                            }
                        }

                        Text {
                            Layout.preferredWidth: 38
                            horizontalAlignment: Text.AlignRight
                            text: modelData.durationText
                            color: "#767882"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }

            // Footer buttons
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "多碟专辑请保持专辑名与歌手一致，抓轨将自动按 DISC 1/2 归并至同一张唱片"
                    color: "#747680"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: 76
                    height: 32
                    radius: 8
                    color: cancelBtnM.containsMouse ? "#20FFFFFF" : "#12FFFFFF"
                    border.width: 1
                    border.color: "#22FFFFFF"
                    Text { anchors.centerIn: parent; text: "取消"; color: "#D6D6DC"; font.pixelSize: 12 }
                    MouseArea { id: cancelBtnM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() }
                }

                Rectangle {
                    width: 106
                    height: 32
                    radius: 8
                    color: saveBtnM.containsMouse ? "#FFFFFF" : "#EBEBF0"
                    Text { anchors.centerIn: parent; text: "保存并应用"; color: "#141416"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea { id: saveBtnM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.saveAndClose() }
                }
            }
        }
    }
}
