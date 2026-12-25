import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Unified Album Cabinet:
//  - Top dedicated "Optical Drive Loaded" ledge when a physical Audio CD is present
//  - Persistent 3D CdSpineItem instances for both "shelf" (+72 deg spines) and "grid" (172x172 flat covers)
//  - Hover 44% peeking metallic disc with shelf right-edge protection & grid right-neighbor DOF recession
Item {
    id: root

    property string viewMode: "shelf" // "shelf" | "grid"
    property var groups: []
    property color shelfPlankColor: "#26282E"
    property var heroHiddenAlbumId: -1
    property bool heroHiddenPhysicalCd: false

    signal albumOpened(var albumId, var heroRect)
    signal albumPlayRequested(var albumId)
    signal albumFavoriteToggled(var albumId)
    signal physicalCdOpened(var heroRect)
    signal physicalCdPlayRequested()
    signal physicalCdEditRequested()

    // Queries the live unscaled resting coordinate rect of any album on the bookshelf
    // (used when closing AlbumDetailView so the case returns to its EXACT real slot even after resize!)
    function lookupHeroRectInCabinet(albumId, isPhysicalCd) {
        if (isPhysicalCd) {
            return cdController.hasDisc ? physicalCdItem.getHeroRectIn(root) : null
        }
        for (var g = 0; g < groupRepeater.count; ++g) {
            var grp = groupRepeater.itemAt(g)
            if (!grp) continue
            var rect = grp.findAlbumHeroRect(albumId)
            if (rect) return rect
        }
        return null
    }

    readonly property bool isGrid: viewMode === "grid"
    readonly property int horizontalPad: Math.max(16, Math.min(36, Math.round(width * 0.032)))
    readonly property real innerWidth: Math.max(200, width - horizontalPad * 2)

    // Shelf metrics (expanded to 228px so hovering exposes cover + 44% peeking metallic disc cleanly)
    readonly property int spineSlotWidth: 56
    readonly property int spineExpandDelta: 228
    readonly property int shelfRowHeight: 222
    readonly property int spinesPerRow: Math.max(2, Math.floor((innerWidth - 248) / spineSlotWidth))

    // Fixed-size Flat Grid metrics (cover ALWAYS stays 172x172 — zero jitter when resizing window!)
    readonly property int gridCoverSize: 172
    readonly property int gridColGap: 18
    readonly property int gridRowHeight: 238 // 172 cover + 46 caption + 20 row gap
    readonly property int gridColumns: Math.max(1, Math.floor((innerWidth + gridColGap) / (gridCoverSize + gridColGap)))

    QtObject {
        id: cdHeaderCreamGroup
        property var meltedButton: null
    }

    Flickable {
        id: scrollArea
        anchors.fill: parent
        contentWidth: width
        contentHeight: mainColumn.implicitHeight + 132
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        Column {
            id: mainColumn
            x: root.horizontalPad
            y: 20
            width: root.innerWidth
            spacing: 28

            // =================================================================
            // DEDICATED "OPTICAL DRIVE IN DISC" TOP SHELF GROUP (V0.4)
            // =================================================================
            Column {
                id: cdGroupBlock
                visible: cdController.hasDisc
                width: mainColumn.width
                spacing: 14
                z: 40

                // Optical drive status header + breathing dot + edit/eject CreamButtons
                RowLayout {
                    width: parent.width
                    spacing: 10
                    z: 25

                    Row {
                        spacing: 7
                        Layout.alignment: Qt.AlignVCenter

                        SvgIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "disc"
                            size: 14
                            color: "#8CC4FF"
                        }

                        // Subtle breathing LED indicator
                        Rectangle {
                            id: driveLed
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6
                            height: 6
                            radius: 3
                            color: cdController.isRipping ? "#F5C451" : "#6EE7B7"
                            opacity: 0.9

                            SequentialAnimation on opacity {
                                running: cdController.hasDisc && root.visible
                                loops: Animation.Infinite
                                NumberAnimation { to: 0.35; duration: 1200; easing.type: Easing.InOutSine }
                                NumberAnimation { to: 0.95; duration: 1200; easing.type: Easing.InOutSine }
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "光驱在碟"
                            color: "#ECECF2"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    // Optical drive hardware badge
                    Rectangle {
                        height: 20
                        radius: 10
                        implicitWidth: driveBadgeText.implicitWidth + 14
                        color: "#148CC4FF"
                        border.width: 1
                        border.color: "#288CC4FF"

                        Text {
                            id: driveBadgeText
                            anchors.centerIn: parent
                            text: cdController.driveLetter + (cdController.driveModel !== "" ? (" · " + cdController.driveModel) : "")
                            color: "#A8D0FF"
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }
                    }

                    Text {
                        visible: root.width >= 680 && cdController.metadataStatusText !== ""
                        text: cdController.metadataStatusText
                        color: "#7C7C86"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.maximumWidth: 260
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: "#16FFFFFF"
                    }

                    Row {
                        spacing: 4
                        Layout.alignment: Qt.AlignTop

                        CreamButton {
                            iconName: "edit-tag"
                            label: "编辑标签"
                            iconSize: 14
                            baseWidth: 28
                            baseHeight: 28
                            meltedHeight: 52
                            groupState: cdHeaderCreamGroup
                            onClicked: root.physicalCdEditRequested()
                        }

                        CreamButton {
                            iconName: "eject"
                            label: "弹出光盘"
                            iconSize: 14
                            baseWidth: 28
                            baseHeight: 28
                            meltedHeight: 52
                            enabledBtn: !cdController.isEjecting
                            groupState: cdHeaderCreamGroup
                            onClicked: cdController.ejectDisc()
                        }
                    }
                }

                // Optical drive shelf stage
                Item {
                    id: cdStage
                    width: parent.width
                    height: root.isGrid ? (root.gridCoverSize + 46) : root.shelfRowHeight
                    Behavior on height { NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }

                    // Physical shelf ledge (shelf mode only)
                    Item {
                        x: 0
                        y: 178
                        width: cdStage.width
                        height: 34
                        z: 1
                        opacity: root.isGrid ? 0.0 : 1.0
                        visible: opacity > 0.01
                        Behavior on opacity { NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 14
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#181B22" }
                                GradientStop { position: 0.65; color: "#21252E" }
                                GradientStop { position: 1.0; color: "#2A2F3A" }
                            }
                        }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.topMargin: 14
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 6
                            radius: 2
                            color: root.shelfPlankColor
                            Behavior on color { ColorAnimation { duration: 420 } }

                            Rectangle {
                                anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                                height: 1; color: "#2A8CC4FF"
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
                                height: 1; color: "#52000000"
                            }
                        }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.topMargin: 20
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 11
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#2C000000" }
                                GradientStop { position: 0.55; color: "#0D000000" }
                                GradientStop { position: 1.0; color: "#00000000" }
                            }
                        }
                    }

                    // Physical CD 3D case + 4-stage insertion & reverse ejection
                    CdSpineItem {
                        id: physicalCdItem
                        x: root.isGrid ? 0 : 10
                        y: root.isGrid ? 0 : 4
                        z: 20
                        itemIndex: 0
                        viewMode: root.viewMode
                        isPhysicalCd: true
                        insertSequence: cdController.insertSequence
                        ejecting: cdController.isEjecting
                        isCurrentlyPlaying: appController.hasActivePlayback && appController.isPlayingPhysicalCd
                        isActivelyPlayingAudio: isCurrentlyPlaying && appController.isPlaying
                        heroHidden: root.heroHiddenPhysicalCd
                        albumId: -9000
                        title: cdController.albumTitle !== "" ? cdController.albumTitle : "实体音频 CD"
                        artist: cdController.albumArtist !== "" ? cdController.albumArtist : "未知艺术家"
                        year: cdController.albumYear
                        coverUrl: cdController.coverUrl
                        accentColor: cdController.accentColor
                        isFavorite: false
                        trackCount: cdController.trackCount

                        onOpened: function(id, rect) { root.physicalCdOpened(rect) }
                        onPlayRequested: root.physicalCdPlayRequested()
                    }

                    // Subtle inline CD track/rip summary beside the physical CD in shelf mode
                    Column {
                        visible: !root.isGrid && root.width >= 600
                        x: 312
                        y: 44
                        width: Math.max(120, cdStage.width - 324)
                        spacing: 5
                        opacity: physicalCdItem.openProgress > 0.5 ? 0.35 : 0.92
                        Behavior on opacity { NumberAnimation { duration: 240 } }

                        Text {
                            width: parent.width
                            text: cdController.albumTitle !== "" ? cdController.albumTitle : "实体音频 CD"
                            color: "#ECECF2"
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: cdController.albumArtist
                            color: cdController.accentColor
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: cdController.metaText
                            color: "#7E7E88"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                            elide: Text.ElideRight
                        }

                        // Thin 3px progress feedback right on the shelf if ripping is active
                        Item {
                            visible: cdController.isRipping
                            width: Math.min(parent.width, 240)
                            height: 22

                            Rectangle {
                                y: 4
                                width: parent.width
                                height: 3
                                radius: 1.5
                                color: "#22FFFFFF"

                                Rectangle {
                                    width: parent.width * cdController.ripProgress
                                    height: parent.height
                                    radius: 1.5
                                    color: "#8CC4FF"
                                    Behavior on width { NumberAnimation { duration: 180 } }
                                }
                            }

                            Text {
                                y: 10
                                text: cdController.ripStatusText
                                color: "#9EA0AA"
                                font.pixelSize: 10
                                font.features: ({ "tnum": 1 })
                            }
                        }
                    }
                }
            }

            // =================================================================
            // LOCAL LIBRARY ALBUM GROUPS
            // =================================================================
            Repeater {
                id: groupRepeater
                model: root.groups

                Column {
                    id: groupBlock
                    required property var modelData
                    readonly property var albumList: modelData.albums
                    readonly property int albumCount: albumList ? albumList.length : 0
                    readonly property int shelfRowCount: Math.max(1, Math.ceil(albumCount / root.spinesPerRow))
                    readonly property int gridRowCount: Math.max(1, Math.ceil(albumCount / root.gridColumns))

                    function findAlbumHeroRect(targetAlbumId) {
                        for (var i = 0; i < albumRepeater.count; ++i) {
                            var item = albumRepeater.itemAt(i)
                            if (item && item.albumId === targetAlbumId) {
                                return item.getHeroRectIn(root)
                            }
                        }
                        return null
                    }

                    width: mainColumn.width
                    spacing: 14

                    // Low-key minimalist group header
                    RowLayout {
                        width: parent.width
                        spacing: 10

                        Text {
                            text: groupBlock.modelData.title
                            color: "#8E8E93"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Text {
                            text: groupBlock.albumCount
                            color: "#5C5C62"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#10FFFFFF"
                        }
                    }

                    // Unified coordinate stage hosting both shelf ledges and persistent 3D CD instances
                    Item {
                        id: stage
                        width: parent.width
                        height: root.isGrid
                                ? Math.max(root.gridRowHeight, groupBlock.gridRowCount * root.gridRowHeight - 16)
                                : (groupBlock.shelfRowCount * root.shelfRowHeight)

                        Behavior on height {
                            NumberAnimation { duration: 380; easing.type: Easing.OutCubic }
                        }

                        property int hoveredShelfIndex: -1
                        property int hoveredGridIndex: -1

                        // Physical Shelf Ledges
                        Repeater {
                            model: groupBlock.shelfRowCount

                            Item {
                                required property int index
                                x: 0
                                y: index * root.shelfRowHeight + 178
                                width: stage.width
                                height: 34
                                z: 1
                                opacity: root.isGrid ? 0.0 : 1.0
                                visible: opacity > 0.01
                                Behavior on opacity { NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }

                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 14
                                    gradient: Gradient {
                                        GradientStop { position: 0.0; color: "#18191D" }
                                        GradientStop { position: 0.65; color: "#212228" }
                                        GradientStop { position: 1.0; color: "#292B31" }
                                    }
                                }

                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.topMargin: 14
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 6
                                    radius: 2
                                    color: root.shelfPlankColor
                                    Behavior on color { ColorAnimation { duration: 420 } }

                                    Rectangle {
                                        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                                        height: 1; color: "#20FFFFFF"
                                    }
                                    Rectangle {
                                        anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
                                        height: 1; color: "#52000000"
                                    }
                                }

                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.topMargin: 20
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 11
                                    gradient: Gradient {
                                        GradientStop { position: 0.0; color: "#2C000000" }
                                        GradientStop { position: 0.55; color: "#0D000000" }
                                        GradientStop { position: 1.0; color: "#00000000" }
                                    }
                                }
                            }
                        }

                        // Persistent 3D CD instances
                        Repeater {
                            id: albumRepeater
                            model: groupBlock.albumList

                            CdSpineItem {
                                id: cdItem
                                required property int index
                                required property var modelData

                                readonly property int shelfRow: Math.floor(index / root.spinesPerRow)
                                readonly property int shelfCol: index % root.spinesPerRow
                                readonly property bool pushedRight: !root.isGrid &&
                                                                    stage.hoveredShelfIndex >= 0 &&
                                                                    Math.floor(stage.hoveredShelfIndex / root.spinesPerRow) === shelfRow &&
                                                                    index > stage.hoveredShelfIndex

                                readonly property int gridRow: Math.floor(index / root.gridColumns)
                                readonly property int gridCol: index % root.gridColumns

                                // Right-edge anti-clipping protection when expanded shelf disc peeks 44%
                                readonly property real baseShelfX: 10 + shelfCol * root.spineSlotWidth
                                readonly property real maxVisibleRight: stage.width - 6
                                readonly property real expandedRightEdge: baseShelfX + 276
                                edgeShiftX: (!root.isGrid && expandedRightEdge > maxVisibleRight)
                                            ? -(expandedRightEdge - maxVisibleRight)
                                            : 0

                                // Flat grid right-neighbor depth-of-field recession (same row, immediate right column)
                                isRightNeighborOfHovered: root.isGrid &&
                                                          stage.hoveredGridIndex >= 0 &&
                                                          Math.floor(stage.hoveredGridIndex / root.gridColumns) === gridRow &&
                                                          index === stage.hoveredGridIndex + 1

                                x: root.isGrid
                                   ? (gridCol * (root.gridCoverSize + root.gridColGap))
                                   : (baseShelfX + (pushedRight ? root.spineExpandDelta : 0))
                                y: root.isGrid
                                   ? (gridRow * root.gridRowHeight)
                                   : (4 + shelfRow * root.shelfRowHeight)

                                Behavior on x { NumberAnimation { duration: 380; easing.type: Easing.OutCubic } }
                                Behavior on y { NumberAnimation { duration: 380; easing.type: Easing.OutCubic } }

                                itemIndex: index
                                viewMode: root.viewMode
                                albumId: modelData.albumId
                                title: modelData.title
                                artist: modelData.artist
                                year: modelData.year
                                coverUrl: modelData.coverUrl
                                accentColor: modelData.accentColor
                                isFavorite: modelData.isFavorite
                                trackCount: modelData.trackCount
                                isCurrentlyPlaying: appController.hasActivePlayback &&
                                                    !appController.isPlayingPhysicalCd &&
                                                    appController.playingAlbumId === modelData.albumId
                                isActivelyPlayingAudio: isCurrentlyPlaying && appController.isPlaying
                                heroHidden: !root.heroHiddenPhysicalCd && root.heroHiddenAlbumId === modelData.albumId

                                onShelfHoverChanged: function(isHov) {
                                    if (isHov) {
                                        stage.hoveredShelfIndex = index
                                    } else if (stage.hoveredShelfIndex === index) {
                                        stage.hoveredShelfIndex = -1
                                    }
                                }
                                onGridHoverChanged: function(isHov) {
                                    if (isHov) {
                                        stage.hoveredGridIndex = index
                                    } else if (stage.hoveredGridIndex === index) {
                                        stage.hoveredGridIndex = -1
                                    }
                                }
                                onOpened: function(id, rect) { root.albumOpened(id, rect) }
                                onPlayRequested: function(id) { root.albumPlayRequested(id) }
                                onFavoriteToggled: function(id) { root.albumFavoriteToggled(id) }
                            }
                        }
                    }
                }
            }
        }
    }
}
