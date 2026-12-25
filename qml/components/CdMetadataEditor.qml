import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts

// Physical CD Release Edition Switcher & Manual Tag / Cover Editor Overlay (z: 68).
// Supports multi-release horizontal candidate cards, drag-and-drop / FileDialog cover replacement,
// and rapid Enter-to-next-track editing for rare/offline discs.
Item {
    id: root

    property bool opened: false
    signal closeRequested()

    property string draftTitle: ""
    property string draftArtist: ""
    property string draftYear: ""
    property url pendingCoverUrl: ""
    property string previewCoverUrl: ""
    property var draftTrackTitles: []

    visible: opacity > 0.005
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    function loadFromController() {
        draftTitle = cdController.albumTitle
        draftArtist = cdController.albumArtist
        draftYear = cdController.albumYear > 0 ? String(cdController.albumYear) : ""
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
        cdController.applyMetadataEdits(draftTitle, draftArtist, yr, draftTrackTitles, pendingCoverUrl)
        root.closeRequested()
    }

    onOpenedChanged: {
        if (opened) {
            loadFromController()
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
        width: Math.min(parent.width - 48, 660)
        height: Math.min(parent.height - 64, 640)
        radius: 14
        color: "#F61D1E23"
        border.width: 1
        border.color: "#28FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent } // Absorb background clicks

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 14

            // Header bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon { name: "edit-tag"; size: 17; color: "#8CC4FF" }

                Column {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "版本与标签编辑"
                        color: "#F5F5F7"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: "DiscID: " + (cdController.discId !== "" ? cdController.discId : "—")
                        color: "#767680"
                        font.pixelSize: 10
                        font.family: "Consolas"
                    }
                }

                // Online refresh button
                Rectangle {
                    height: 28
                    radius: 7
                    implicitWidth: refreshRow.implicitWidth + 18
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
                            text: cdController.isLoadingMetadata ? "查询中..." : "重新联网查询"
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

            // Multi-release horizontal candidate strip (shown when MusicBrainz returned editions)
            ColumnLayout {
                visible: cdController.candidates.length > 0
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: "匹配到的发行版本（点击切换）"
                    color: "#8E8E96"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 54
                    orientation: ListView.Horizontal
                    spacing: 8
                    clip: true
                    model: cdController.candidates

                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool sel: Boolean(modelData.selected)
                        width: Math.max(150, Math.min(240, candCol.implicitWidth + 24))
                        height: 50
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
                                font.pixelSize: 12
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

            // Cover DropArea + Album Metadata Form
            RowLayout {
                Layout.fillWidth: true
                spacing: 16

                // Interactive Cover Art Replacement Box (Click OR Drag & Drop image)
                Rectangle {
                    id: coverDropBox
                    Layout.preferredWidth: 118
                    Layout.preferredHeight: 118
                    radius: 8
                    color: "#24262E"
                    border.width: coverDropArea.containsDrag ? 2 : 1
                    border.color: coverDropArea.containsDrag ? "#8CC4FF" : "#24FFFFFF"
                    clip: true

                    Image {
                        anchors.fill: parent
                        source: root.previewCoverUrl
                        fillMode: Image.PreserveAspectCrop
                        smooth: true
                        mipmap: true
                        visible: root.previewCoverUrl !== ""
                    }

                    SvgIcon {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -8
                        name: "disc"
                        size: 32
                        color: "#52FFFFFF"
                        visible: root.previewCoverUrl === ""
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 24
                        color: "#B4101116"
                        Text {
                            anchors.centerIn: parent
                            text: coverDropArea.containsDrag ? "松开替换封面" : "点击或拖拽换封面"
                            color: "#ECECF2"
                            font.pixelSize: 10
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

                // Album Title / Artist / Year Inputs
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "专辑"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 34 }
                        TextField {
                            id: albumTitleField
                            Layout.fillWidth: true
                            implicitHeight: 32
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
                        Text { text: "歌手"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 34 }
                        TextField {
                            id: albumArtistField
                            Layout.fillWidth: true
                            implicitHeight: 32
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
                        Text { text: "年份"; color: "#8E8E96"; font.pixelSize: 12; Layout.preferredWidth: 34 }
                        TextField {
                            id: albumYearField
                            Layout.preferredWidth: 110
                            implicitHeight: 32
                            text: root.draftYear
                            onTextEdited: root.draftYear = text
                            color: "#F5F5F7"
                            placeholderText: "例如 2007"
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
                        Text {
                            Layout.fillWidth: true
                            text: "曲目框内按 Enter 自动跳下一首"
                            color: "#6C6C76"
                            font.pixelSize: 10
                            horizontalAlignment: Text.AlignRight
                        }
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
                    spacing: 6
                    model: cdController.editableTracks
                    boundsBehavior: Flickable.StopAtBounds

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: RowLayout {
                        id: editTrackRow
                        required property int index
                        required property var modelData
                        width: trackEditList.width - 6
                        height: 32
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
                            implicitHeight: 30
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
                    text: "修改将自动记住于本地 DiscID 缓存，并同步用于播放与抓轨"
                    color: "#747680"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: 78
                    height: 34
                    radius: 8
                    color: cancelBtnM.containsMouse ? "#20FFFFFF" : "#12FFFFFF"
                    border.width: 1
                    border.color: "#22FFFFFF"
                    Text { anchors.centerIn: parent; text: "取消"; color: "#D6D6DC"; font.pixelSize: 12 }
                    MouseArea { id: cancelBtnM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() }
                }

                Rectangle {
                    width: 108
                    height: 34
                    radius: 8
                    color: saveBtnM.containsMouse ? "#FFFFFF" : "#EBEBF0"
                    Text { anchors.centerIn: parent; text: "保存并应用"; color: "#141416"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea { id: saveBtnM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.saveAndClose() }
                }
            }
        }
    }
}
