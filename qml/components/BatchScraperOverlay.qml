import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

// One-Click Library Batch Metadata & Cover Scraper Overlay (z: 68)
// Binds directly to libraryMetaController & appController.writeTagsToFiles.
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

    readonly property int totalGapCount: libraryMetaController.batchItems ? libraryMetaController.batchItems.length : 0
    readonly property int matchedCount: {
        var list = libraryMetaController.batchItems || []
        var c = 0
        for (var i = 0; i < list.length; ++i) {
            if (list[i].matched) c++
        }
        return c
    }
    readonly property int selectedMatchedCount: {
        var list = libraryMetaController.batchItems || []
        var c = 0
        for (var i = 0; i < list.length; ++i) {
            if (list[i].matched && list[i].selected) c++
        }
        return c
    }

    function sourceBadgeColor(sourceName) {
        if (sourceName === "网易云") return "#E05A5A"
        if (sourceName === "Apple Music") return "#E65C82"
        return root.lightSurface ? "#2B5B84" : "#8CC4FF"
    }

    visible: opacity > 0.005
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    onOpenedChanged: {
        if (opened && !libraryMetaController.isBatchScraping && root.totalGapCount === 0) {
            libraryMetaController.scanLibraryGaps()
        }
    }

    // Dimmed backdrop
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

    // Main Modal Surface
    Rectangle {
        id: panelCard
        anchors.centerIn: parent
        width: Math.min(parent.width - 36, 920)
        height: Math.min(parent.height - 44, 720)
        radius: 14
        color: root.panelBg
        border.width: 1
        border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#28FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        // Crisp 1px top specular bevel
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
            // HEADER + ACTION BAR
            // =================================================================
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon {
                    name: "search"
                    size: 17
                    color: root.lightSurface ? root.accentPrimary : root.accentSoft
                }

                Column {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "唱片库智能批量补全"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F5F5F7"
                        font.family: Theme.fontFamily
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Text {
                        text: root.totalGapCount > 0
                              ? ("扫描到 " + root.totalGapCount + " 张待完善专辑  ·  已智能匹配 " + root.matchedCount + " 张")
                              : "自动检测缺失封面或发行年份的本地专辑"
                        color: root.themeSpec ? root.themeSpec.textMuted : "#767680"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.features: ({ "tnum": 1 })
                    }
                }

                // Rescan library gaps button
                Rectangle {
                    height: 30
                    width: rescanRow.implicitWidth + 18
                    radius: 8
                    color: rescanM.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#20FFFFFF"
                    opacity: libraryMetaController.isBatchScraping ? 0.45 : 1.0

                    Row {
                        id: rescanRow
                        anchors.centerIn: parent
                        spacing: 6
                        SvgIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "refresh"
                            size: 12
                            color: root.themeSpec ? root.themeSpec.iconDefault : "#D6D6DC"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "重新扫描缺失项"
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#E6E6EC"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }

                    MouseArea {
                        id: rescanM
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !libraryMetaController.isBatchScraping
                        cursorShape: Qt.PointingHandCursor
                        onClicked: libraryMetaController.scanLibraryGaps()
                    }
                }

                // Start / Cancel Smart Batch Match button
                Rectangle {
                    height: 30
                    width: batchToggleRow.implicitWidth + 20
                    radius: 8
                    color: libraryMetaController.isBatchScraping
                           ? (batchToggleM.containsMouse ? "#D94452" : "#B83442")
                           : (root.lightSurface
                              ? (batchToggleM.containsMouse ? "#2B2D35" : "#191A1E")
                              : (batchToggleM.containsMouse ? "#FFFFFF" : "#EBEBF0"))
                    opacity: (!libraryMetaController.isBatchScraping && root.totalGapCount === 0) ? 0.45 : 1.0

                    Row {
                        id: batchToggleRow
                        anchors.centerIn: parent
                        spacing: 6
                        SvgIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: libraryMetaController.isBatchScraping ? "win-close" : "search"
                            size: 12
                            color: libraryMetaController.isBatchScraping
                                   ? "#FFFFFF"
                                   : (root.lightSurface ? "#FFFFFF" : "#141416")
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: libraryMetaController.isBatchScraping ? "停止批量匹配" : "开始智能批量匹配"
                            color: libraryMetaController.isBatchScraping
                                   ? "#FFFFFF"
                                   : (root.lightSurface ? "#FFFFFF" : "#141416")
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        id: batchToggleM
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: libraryMetaController.isBatchScraping || root.totalGapCount > 0
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (libraryMetaController.isBatchScraping) {
                                libraryMetaController.cancelBatchScrape()
                            } else {
                                libraryMetaController.startBatchScrape()
                            }
                        }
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
            // SLIM PROGRESS BAR + STATUS + WRITE-BACK TOGGLE
            // =================================================================
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Text {
                        Layout.fillWidth: true
                        text: libraryMetaController.batchStatusText !== ""
                              ? libraryMetaController.batchStatusText
                              : (root.totalGapCount === 0 ? "当前唱片库所有专辑封面与年份均已完整" : "点击「开始智能批量匹配」自动检索高清封面与年份")
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#989AA4"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }

                    // Header Checkbox: 写回本地音频文件
                    Item {
                        implicitWidth: batchWriteCbRow.implicitWidth
                        implicitHeight: Math.max(22, batchWriteCbRow.implicitHeight)

                        Row {
                            id: batchWriteCbRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 7

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 15
                                height: 15
                                radius: 4
                                color: appController.writeTagsToFiles
                                       ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                       : "transparent"
                                border.width: 1.5
                                border.color: appController.writeTagsToFiles
                                              ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                              : (root.themeSpec ? root.themeSpec.borderHighlight : "#44FFFFFF")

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
                                        ctx.moveTo(3.5, 7.8)
                                        ctx.lineTo(6.3, 10.6)
                                        ctx.lineTo(11.6, 4.6)
                                        ctx.stroke()
                                    }
                                }
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "写回本地音频文件"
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
                }

                // Slim 3px progress bar
                Rectangle {
                    Layout.fillWidth: true
                    height: 3
                    radius: 1.5
                    color: root.lightSurface ? "#18191A1E" : "#18FFFFFF"

                    Rectangle {
                        width: parent.width * Math.max(0.0, Math.min(1.0, libraryMetaController.batchProgress))
                        height: parent.height
                        radius: 1.5
                        color: root.lightSurface ? root.accentPrimary : root.accentSoft
                        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                }
            }

            // =================================================================
            // SIDE-BY-SIDE COMPARISON LIST (Current Album <-> Matched Online Result)
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"
                clip: true

                // Empty state when no gaps found
                Column {
                    anchors.centerIn: parent
                    spacing: 8
                    visible: root.totalGapCount === 0

                    SvgIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: "shelf"
                        size: 34
                        color: root.themeSpec ? root.themeSpec.textMuted : "#5C5E68"
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "唱片库信息已很完整"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "未检测到缺失封面或缺失年份的专辑，可点击右上角「重新扫描缺失项」复查"
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#848690"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }

                ListView {
                    id: batchList
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: root.totalGapCount > 0
                    spacing: 8
                    clip: true
                    model: libraryMetaController.batchItems
                    boundsBehavior: Flickable.StopAtBounds

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: batchRow
                        required property int index
                        required property var modelData

                        readonly property int rowIndex: modelData.index !== undefined ? modelData.index : index
                        readonly property bool isMatched: Boolean(modelData.matched)
                        readonly property bool isSelected: Boolean(modelData.selected)
                        readonly property bool isApplied: modelData.status === "已应用" || Boolean(modelData.applied)
                        readonly property string srcName: modelData.matchedSource || modelData.sourceName || ""
                        readonly property string curCover: modelData.currentCoverUrl || modelData.coverUrl || ""
                        readonly property string curTitle: modelData.currentTitle || modelData.title || "未知专辑"
                        readonly property string curArtist: modelData.currentArtist || modelData.artist || "未知艺术家"
                        readonly property int curYear: modelData.currentYear !== undefined ? modelData.currentYear : (modelData.year || 0)

                        width: batchList.width - 6
                        height: 78
                        radius: 9
                        color: root.lightSurface ? "#FFFFFF" : "#181A20"
                        border.width: 1
                        border.color: batchRow.isMatched && batchRow.isSelected
                                      ? Theme.withAlpha(root.accentSoft, 0.48)
                                      : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            // =================================================
                            // LEFT SIDE: CURRENT LOCAL ALBUM + MISSING BADGES
                            // =================================================
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 100
                                spacing: 10

                                RoundedCoverArt {
                                    themeSpec: root.themeSpec
                                    Layout.preferredWidth: 56
                                    Layout.preferredHeight: 56
                                    sourceUrl: batchRow.curCover
                                    radius: 6
                                    fallbackIconSize: 20
                                    decodeSize: 128
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        Layout.fillWidth: true
                                        text: batchRow.curTitle
                                        color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: batchRow.curYear > 0
                                              ? (batchRow.curArtist + " · " + batchRow.curYear)
                                              : batchRow.curArtist
                                        color: root.themeSpec ? root.themeSpec.textSecondary : "#8E909A"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }

                                    // Missing gap badges (缺封面 / 缺年份)
                                    Row {
                                        spacing: 5

                                        Rectangle {
                                            visible: Boolean(batchRow.modelData.missingCover)
                                            height: 16
                                            width: missCovTxt.implicitWidth + 10
                                            radius: 4
                                            color: root.lightSurface ? "#1CD9534F" : "#28E66A6A"
                                            Text {
                                                id: missCovTxt
                                                anchors.centerIn: parent
                                                text: "缺封面"
                                                color: root.lightSurface ? "#C43B37" : "#F28B8B"
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 9
                                                font.weight: Font.Medium
                                            }
                                        }

                                        Rectangle {
                                            visible: Boolean(batchRow.modelData.missingYear)
                                            height: 16
                                            width: missYrTxt.implicitWidth + 10
                                            radius: 4
                                            color: root.lightSurface ? "#1CD4961C" : "#28E8C372"
                                            Text {
                                                id: missYrTxt
                                                anchors.centerIn: parent
                                                text: "缺年份"
                                                color: root.lightSurface ? "#9E6C0E" : "#F0CE82"
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 9
                                                font.weight: Font.Medium
                                            }
                                        }

                                        Rectangle {
                                            visible: Boolean(batchRow.modelData.missingMeta) &&
                                                     !Boolean(batchRow.modelData.missingCover) &&
                                                     !Boolean(batchRow.modelData.missingYear)
                                            height: 16
                                            width: missMetaTxt.implicitWidth + 10
                                            radius: 4
                                            color: root.controlBg
                                            Text {
                                                id: missMetaTxt
                                                anchors.centerIn: parent
                                                text: "信息待补"
                                                color: root.themeSpec ? root.themeSpec.textSecondary : "#A6A8B2"
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 9
                                                font.weight: Font.Medium
                                            }
                                        }
                                    }
                                }
                            }

                            // Center directional connector
                            Item {
                                Layout.preferredWidth: 26
                                Layout.fillHeight: true

                                Text {
                                    anchors.centerIn: parent
                                    text: "──▸"
                                    color: batchRow.isMatched
                                           ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                           : (root.themeSpec ? root.themeSpec.textMuted : "#52545E")
                                    font.pixelSize: 11
                                }
                            }

                            // =================================================
                            // RIGHT SIDE: MATCHED ONLINE METADATA + CHECKBOX + APPLY
                            // =================================================
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 115
                                spacing: 10

                                // Unmatched status placeholder
                                Item {
                                    visible: !batchRow.isMatched
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        text: (batchRow.modelData.status && batchRow.modelData.status !== "")
                                              ? batchRow.modelData.status
                                              : "等待匹配..."
                                        color: root.themeSpec ? root.themeSpec.textMuted : "#70727C"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                    }
                                }

                                // Matched artwork
                                RoundedCoverArt {
                                    visible: batchRow.isMatched
                                    themeSpec: root.themeSpec
                                    Layout.preferredWidth: 56
                                    Layout.preferredHeight: 56
                                    sourceUrl: batchRow.modelData.matchedCoverUrl || ""
                                    radius: 6
                                    fallbackIconSize: 20
                                    decodeSize: 128
                                }

                                // Matched metadata & source badge
                                ColumnLayout {
                                    visible: batchRow.isMatched
                                    Layout.fillWidth: true
                                    spacing: 3

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 5

                                        Rectangle {
                                            visible: batchRow.srcName !== ""
                                            height: 15
                                            width: matchSrcTxt.implicitWidth + 8
                                            radius: 4
                                            color: Theme.withAlpha(root.sourceBadgeColor(batchRow.srcName), 0.18)
                                            Text {
                                                id: matchSrcTxt
                                                anchors.centerIn: parent
                                                text: batchRow.srcName
                                                color: root.sourceBadgeColor(batchRow.srcName)
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 9
                                                font.weight: Font.DemiBold
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: batchRow.modelData.matchedTitle || ""
                                            color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: {
                                            var p = []
                                            if (batchRow.modelData.matchedArtist) p.push(batchRow.modelData.matchedArtist)
                                            if (batchRow.modelData.matchedYear > 0) p.push(batchRow.modelData.matchedYear)
                                            return p.join(" · ")
                                        }
                                        color: root.themeSpec ? root.themeSpec.textSecondary : "#989AA4"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        visible: batchRow.modelData.status && batchRow.modelData.status !== ""
                                        text: batchRow.modelData.status || ""
                                        color: batchRow.isApplied
                                               ? (root.lightSurface ? "#1F8A5B" : "#6EE7B7")
                                               : (root.themeSpec ? root.themeSpec.textMuted : "#787A84")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 10
                                    }
                                }

                                // Selection checkbox for batch apply
                                Rectangle {
                                    visible: batchRow.isMatched
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    radius: 4
                                    color: batchRow.isSelected
                                           ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                           : "transparent"
                                    border.width: 1.5
                                    border.color: batchRow.isSelected
                                                  ? (root.lightSurface ? root.accentPrimary : root.accentSoft)
                                                  : (root.themeSpec ? root.themeSpec.borderHighlight : "#44FFFFFF")

                                    Canvas {
                                        anchors.fill: parent
                                        visible: batchRow.isSelected
                                        onVisibleChanged: if (visible) requestPaint()
                                        onPaint: {
                                            var ctx = getContext("2d")
                                            ctx.reset()
                                            ctx.strokeStyle = root.lightSurface ? "#FFFFFF" : "#121317"
                                            ctx.lineWidth = 2.0
                                            ctx.lineCap = "round"
                                            ctx.lineJoin = "round"
                                            ctx.beginPath()
                                            ctx.moveTo(4.0, 9.2)
                                            ctx.lineTo(7.4, 12.6)
                                            ctx.lineTo(13.8, 5.4)
                                            ctx.stroke()
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: libraryMetaController.toggleBatchItemSelected(batchRow.rowIndex)
                                    }
                                }

                                // Single-item Apply button
                                Rectangle {
                                    visible: batchRow.isMatched
                                    Layout.preferredWidth: 54
                                    Layout.preferredHeight: 28
                                    radius: 7
                                    color: batchRow.isApplied
                                           ? Theme.withAlpha("#44C98C", 0.18)
                                           : (applyOneM.containsMouse ? root.controlHoverBg : root.controlBg)
                                    border.width: 1
                                    border.color: batchRow.isApplied
                                                  ? Theme.withAlpha("#44C98C", 0.45)
                                                  : (root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF")

                                    Text {
                                        anchors.centerIn: parent
                                        text: batchRow.isApplied ? "已应用" : "应用"
                                        color: batchRow.isApplied
                                               ? (root.lightSurface ? "#1F8A5B" : "#6EE7B7")
                                               : (root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                    }

                                    MouseArea {
                                        id: applyOneM
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: !batchRow.isApplied && !libraryMetaController.isWritingTags
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: libraryMetaController.applyBatchItem(batchRow.rowIndex, appController.writeTagsToFiles)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // =================================================================
            // FOOTER: Select All + Close + One-Click Apply All Matched
            // =================================================================
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Quick select-all / deselect-all pill when matched items exist
                Rectangle {
                    visible: root.matchedCount > 0
                    height: 28
                    width: selAllTxt.implicitWidth + 16
                    radius: 7
                    color: selAllM.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF"

                    Text {
                        id: selAllTxt
                        anchors.centerIn: parent
                        text: root.selectedMatchedCount < root.matchedCount ? "全选已匹配" : "取消全选"
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#C8C8CE"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: selAllM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: libraryMetaController.selectAllBatchItems(root.selectedMatchedCount < root.matchedCount)
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: root.selectedMatchedCount > 0
                          ? ("已勾选 " + root.selectedMatchedCount + " 张专辑" + (appController.writeTagsToFiles ? " · 将同步无损回写音频标签" : ""))
                          : "匹配完成后可逐项核对或一键批量应用"
                    color: root.themeSpec ? root.themeSpec.textMuted : "#747680"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: 72
                    height: 32
                    radius: 8
                    color: closeFootM.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF"
                    Text {
                        anchors.centerIn: parent
                        text: "关闭"
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#D6D6DC"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: closeFootM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }

                Rectangle {
                    height: 32
                    width: applyAllTxt.implicitWidth + 28
                    radius: 8
                    color: root.lightSurface
                           ? (applyAllM.containsMouse ? "#2B2D35" : "#191A1E")
                           : (applyAllM.containsMouse ? "#FFFFFF" : "#EBEBF0")
                    opacity: (root.selectedMatchedCount > 0 && !libraryMetaController.isBatchScraping && !libraryMetaController.isWritingTags)
                             ? 1.0
                             : 0.42

                    Text {
                        id: applyAllTxt
                        anchors.centerIn: parent
                        text: libraryMetaController.isWritingTags
                              ? "应用中..."
                              : ("一键应用全部已匹配项" + (root.selectedMatchedCount > 0 ? (" (" + root.selectedMatchedCount + ")") : ""))
                        color: root.lightSurface ? "#FFFFFF" : "#141416"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: applyAllM
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: root.selectedMatchedCount > 0 && !libraryMetaController.isBatchScraping && !libraryMetaController.isWritingTags
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: libraryMetaController.applyAllSelectedBatch(appController.writeTagsToFiles)
                    }
                }
            }
        }
    }
}
