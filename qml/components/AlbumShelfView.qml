import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Unified Album Cabinet:
// Uses the EXACT same CdSpineItem instances for both "shelf" (tucked 3D CD spines on ledges)
// and "grid" (flat 172x172 fixed-size covers). Switching modes rotates every album in place
// (+72 deg <-> 0 deg) while smoothly gliding them to their shelf or grid coordinates.
Item {
    id: root

    property string viewMode: "shelf" // "shelf" | "grid"
    property var groups: []
    property color shelfPlankColor: "#26282E"

    signal albumOpened(var albumId)
    signal albumPlayRequested(var albumId)
    signal albumFavoriteToggled(var albumId)

    readonly property bool isGrid: viewMode === "grid"
    readonly property int horizontalPad: Math.max(16, Math.min(36, Math.round(width * 0.032)))
    readonly property real innerWidth: Math.max(200, width - horizontalPad * 2)

    // Shelf metrics (reserve ~160px expansion space per row so pulling a CD forward never wraps)
    readonly property int spineSlotWidth: 56
    readonly property int spineExpandDelta: 154
    readonly property int shelfRowHeight: 222
    readonly property int spinesPerRow: Math.max(2, Math.floor((innerWidth - 168) / spineSlotWidth))

    // Fixed-size Flat Grid metrics (cover ALWAYS stays 172x172 — zero jitter when resizing window!)
    readonly property int gridCoverSize: 172
    readonly property int gridColGap: 18
    readonly property int gridRowHeight: 238 // 172 cover + 46 caption + 20 row gap
    readonly property int gridColumns: Math.max(1, Math.floor((innerWidth + gridColGap) / (gridCoverSize + gridColGap)))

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

            Repeater {
                model: root.groups

                Column {
                    id: groupBlock
                    required property var modelData
                    readonly property var albumList: modelData.albums
                    readonly property int albumCount: albumList ? albumList.length : 0
                    readonly property int shelfRowCount: Math.max(1, Math.ceil(albumCount / root.spinesPerRow))
                    readonly property int gridRowCount: Math.max(1, Math.ceil(albumCount / root.gridColumns))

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

                    // Unified coordinate stage hosting both shelf ledges and the persistent 3D CD instances
                    Item {
                        id: stage
                        width: parent.width
                        height: root.isGrid
                                ? Math.max(root.gridRowHeight, groupBlock.gridRowCount * root.gridRowHeight - 16)
                                : (groupBlock.shelfRowCount * root.shelfRowHeight)

                        Behavior on height {
                            NumberAnimation { duration: 380; easing.type: Easing.OutCubic }
                        }

                        // Index of the currently hovered CD spine within this group (-1 when none)
                        property int hoveredShelfIndex: -1

                        // Physical Shelf Ledges (rendered per shelf row, gently fade out in grid mode)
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

                                // Subtle horizontal depth shelf surface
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

                                // 6px solid anodized front shelf lip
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

                                // Restrained, softly feathered cabinet shadow beneath the ledge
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

                        // Persistent 3D CD instances — NEVER recreated when toggling shelf <-> grid!
                        Repeater {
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

                                x: root.isGrid
                                   ? (gridCol * (root.gridCoverSize + root.gridColGap))
                                   : (10 + shelfCol * root.spineSlotWidth + (pushedRight ? root.spineExpandDelta : 0))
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

                                onShelfHoverChanged: function(isHov) {
                                    if (isHov) {
                                        stage.hoveredShelfIndex = index
                                    } else if (stage.hoveredShelfIndex === index) {
                                        stage.hoveredShelfIndex = -1
                                    }
                                }
                                onOpened: function(id) { root.albumOpened(id) }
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
