import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

// Architectural Bookshelf 2.0 — Unified Album Cabinet:
//  - Dedicated Architectural Slot-in Hi-Fi CD Deck Ledge when a physical Audio CD is present
//  - Theme-driven shelf planks (Anodized Charcoal, Warm Walnut, Light Gallery Oak/Limestone, etc.)
//  - Smooth inertial wheel scrolling with zero scrollbar conflict
//  - Persistent 3D CdSpineItem instances for both "shelf" (+72 deg spines) and "grid" (172x172 flat covers)
Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)

    property string viewMode: "shelf" // "shelf" | "grid"
    property var groups: []
    property color shelfPlankColor: themeSpec ? themeSpec.shelfPlank : "#2B2D34"
    property var heroHiddenAlbumId: -1
    property bool heroHiddenPhysicalCd: false

    signal albumOpened(var albumId, var heroRect)
    signal albumPlayRequested(var albumId)
    signal albumFavoriteToggled(var albumId)
    signal physicalCdOpened(var heroRect)
    signal physicalCdPlayRequested()
    signal physicalCdEditRequested()

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)

    // Queries the live unscaled resting coordinate rect of any album on the bookshelf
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
    readonly property int gridRowHeight: 238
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
        interactive: true

        readonly property real maxContentY: Math.max(0, contentHeight - height)
        property real inertialTargetY: 0

        NumberAnimation {
            id: inertialScrollAnim
            target: scrollArea
            property: "contentY"
            duration: 320
            easing.type: Easing.OutCubic
        }

        // Smooth inertial wheel scrolling (mouse wheel + precision trackpad)
        WheelHandler {
            id: smoothWheel
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                var maxY = scrollArea.maxContentY
                if (maxY <= 0) return

                var deltaPx = 0
                if (event.pixelDelta && Math.abs(event.pixelDelta.y) > 0) {
                    deltaPx = -event.pixelDelta.y * 1.15
                } else {
                    deltaPx = -(event.angleDelta.y / 120.0) * 116.0
                }

                var baseY = inertialScrollAnim.running ? scrollArea.inertialTargetY : scrollArea.contentY
                var nextY = Math.max(0, Math.min(maxY, baseY + deltaPx))
                scrollArea.inertialTargetY = nextY
                inertialScrollAnim.stop()
                inertialScrollAnim.from = scrollArea.contentY
                inertialScrollAnim.to = nextY
                inertialScrollAnim.start()
            }
        }

        onDraggingChanged: {
            if (dragging) {
                inertialScrollAnim.stop()
                inertialTargetY = contentY
            }
        }

        onContentHeightChanged: {
            if (contentY > maxContentY) {
                inertialScrollAnim.stop()
                contentY = maxContentY
                inertialTargetY = maxContentY
            }
        }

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
            // ARCHITECTURAL SLOT-IN HI-FI CD DECK LEDGE (Physical Optical Drive)
            // =================================================================
            Column {
                id: cdGroupBlock
                visible: cdController.hasDisc
                width: mainColumn.width
                spacing: 14
                z: 40

                // Hi-Fi CD Deck Status Header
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
                            color: root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF"
                        }

                        // Restrained breathing deck LED indicator
                        Rectangle {
                            id: driveLed
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6
                            height: 6
                            radius: 3
                            color: cdController.isRipping ? "#E8B848" : "#44C98C"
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
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    // Optical drive hardware badge
                    Rectangle {
                        height: 20
                        radius: 10
                        implicitWidth: driveBadgeText.implicitWidth + 14
                        color: Theme.withAlpha(root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF",
                                               root.lightSurface ? 0.14 : 0.12)
                        border.width: 1
                        border.color: Theme.withAlpha(root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF",
                                                      root.lightSurface ? 0.32 : 0.28)

                        Text {
                            id: driveBadgeText
                            anchors.centerIn: parent
                            text: cdController.driveLetter + (cdController.driveModel !== "" ? (" · " + cdController.driveModel) : "")
                            color: root.lightSurface ? root.themeSpec.accent : "#A8D0FF"
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }
                    }

                    Text {
                        visible: root.width >= 680 && cdController.metadataStatusText !== ""
                        text: cdController.metadataStatusText
                        color: root.themeSpec ? root.themeSpec.textMuted : "#7C7C86"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.maximumWidth: 260
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"
                    }

                    Row {
                        spacing: 4
                        Layout.alignment: Qt.AlignTop

                        CreamButton {
                            themeSpec: root.themeSpec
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
                            themeSpec: root.themeSpec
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

                // Optical drive shelf stage with Architectural Slot-in Hi-Fi CD Deck Ledge
                Item {
                    id: cdStage
                    width: parent.width
                    height: root.isGrid ? (root.gridCoverSize + 46) : root.shelfRowHeight
                    Behavior on height { NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }

                    // Architectural Slot-in Hi-Fi CD Deck Ledge (shelf mode only)
                    Item {
                        x: 0
                        y: 176
                        width: cdStage.width
                        height: 38
                        z: 1
                        opacity: root.isGrid ? 0.0 : 1.0
                        visible: opacity > 0.01
                        Behavior on opacity { NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }

                        // Recessed brushed top deck surface
                        Rectangle {
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 15
                            radius: 2
                            gradient: Gradient {
                                GradientStop { position: 0.00; color: root.themeSpec ? root.themeSpec.shelfTopNear : "#181B22" }
                                GradientStop { position: 0.72; color: root.themeSpec ? root.themeSpec.shelfTopFar : "#232730" }
                                GradientStop { position: 1.00; color: root.shelfPlankColor }
                            }
                        }

                        // Precision machined Hi-Fi CD front faceplate with slot-in slit detail
                        Rectangle {
                            anchors.top: parent.top
                            anchors.topMargin: 15
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 9
                            radius: 2
                            color: root.shelfPlankColor
                            Behavior on color { ColorAnimation { duration: 420 } }

                            // Top anodized specular bevel tinted delicately with deck accent
                            Rectangle {
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                height: 1
                                color: Theme.withAlpha(root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF",
                                                       root.lightSurface ? 0.45 : 0.34)
                            }

                            // Minimalist recessed slot-in disc loading mouth on right half of deck plinth
                            Rectangle {
                                visible: cdStage.width >= 540
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.right: parent.right
                                anchors.rightMargin: 28
                                width: Math.min(200, cdStage.width * 0.24)
                                height: 2
                                radius: 1
                                color: root.lightSurface ? "#48191A1E" : "#80000000"

                                Rectangle {
                                    anchors.top: parent.bottom
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 1
                                    color: root.lightSurface ? "#80FFFFFF" : "#18FFFFFF"
                                }
                            }

                            // Tiny deck indicator pip beside slot
                            Rectangle {
                                visible: cdStage.width >= 540
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.right: parent.right
                                anchors.rightMargin: 16
                                width: 4
                                height: 2
                                radius: 1
                                color: cdController.isRipping ? "#E8B848" : (root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF")
                                opacity: 0.75
                            }

                            // Crisp bottom shadow seam
                            Rectangle {
                                anchors.bottom: parent.bottom
                                anchors.left: parent.left
                                anchors.right: parent.right
                                height: 1
                                color: root.lightSurface ? "#1E191A1E" : "#56000000"
                            }
                        }

                        // Soft architectural under-deck shadow
                        Rectangle {
                            anchors.top: parent.top
                            anchors.topMargin: 24
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 12
                            gradient: Gradient {
                                GradientStop { position: 0.00; color: root.lightSurface ? "#18181612" : "#34000000" }
                                GradientStop { position: 0.55; color: root.lightSurface ? "#08181612" : "#10000000" }
                                GradientStop { position: 1.00; color: "transparent" }
                            }
                        }
                    }

                    // Physical CD 3D case + 4-stage insertion & reverse ejection
                    CdSpineItem {
                        id: physicalCdItem
                        themeSpec: root.themeSpec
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
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: cdController.albumArtist
                            color: root.lightSurface ? root.themeSpec.accent : cdController.accentColor
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: cdController.metaText
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#7E7E88"
                            font.family: Theme.fontFamily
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
                                color: root.themeSpec ? root.themeSpec.borderSubtle : "#22FFFFFF"

                                Rectangle {
                                    width: parent.width * cdController.ripProgress
                                    height: parent.height
                                    radius: 1.5
                                    color: root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF"
                                    Behavior on width { NumberAnimation { duration: 180 } }
                                }
                            }

                            Text {
                                y: 10
                                text: cdController.ripStatusText
                                color: root.themeSpec ? root.themeSpec.textSecondary : "#9EA0AA"
                                font.family: Theme.fontFamily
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
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Text {
                            text: groupBlock.albumCount
                            color: root.themeSpec ? root.themeSpec.textMuted : "#5C5C62"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: root.themeSpec ? root.themeSpec.borderSubtle : "#10FFFFFF"
                        }
                    }

                    // Unified coordinate stage hosting both theme-driven shelf ledges and persistent 3D CD instances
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

                        // Theme-driven Architectural Shelf Planks (Charcoal / Warm Walnut / Light Gallery Oak)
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

                                // Top angled shelf plane (shelfTopNear -> shelfTopFar)
                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 14
                                    gradient: Gradient {
                                        GradientStop {
                                            position: 0.00
                                            color: root.themeSpec ? root.themeSpec.shelfTopNear : "#15161A"
                                        }
                                        GradientStop {
                                            position: 0.70
                                            color: root.themeSpec ? root.themeSpec.shelfTopFar : "#25272E"
                                        }
                                        GradientStop {
                                            position: 1.00
                                            color: root.shelfPlankColor
                                        }
                                    }
                                }

                                // Front plank edge with theme specular highlight
                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.topMargin: 14
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 7
                                    radius: 2
                                    color: root.shelfPlankColor
                                    Behavior on color { ColorAnimation { duration: 420 } }

                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        height: 1
                                        color: root.themeSpec ? root.themeSpec.shelfEdgeHighlight : "#24FFFFFF"
                                    }
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        height: 1
                                        color: root.lightSurface ? "#1A181612" : "#52000000"
                                    }
                                }

                                // Soft underside cast shadow
                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.topMargin: 21
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 12
                                    gradient: Gradient {
                                        GradientStop { position: 0.00; color: root.lightSurface ? "#16181612" : "#30000000" }
                                        GradientStop { position: 0.55; color: root.lightSurface ? "#06181612" : "#0E000000" }
                                        GradientStop { position: 1.00; color: "transparent" }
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

                                themeSpec: root.themeSpec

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

                                // Flat grid right-neighbor depth-of-field recession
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
