import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property string viewMode: "shelf" // "shelf" | "grid"
    property string displayedMode: viewMode
    property var groups: []
    property color shelfPlankColor: "#26282E"

    onViewModeChanged: {
        if (viewMode !== displayedMode) {
            modeSwitchAnim.restart()
        }
    }

    SequentialAnimation {
        id: modeSwitchAnim
        ParallelAnimation {
            NumberAnimation { target: mainColumn; property: "opacity"; to: 0.0; duration: 140; easing.type: Easing.InCubic }
            NumberAnimation { target: mainColumn; property: "scale"; to: 0.965; duration: 140; easing.type: Easing.InCubic }
            NumberAnimation { target: mainColumn; property: "y"; to: 28; duration: 140; easing.type: Easing.InCubic }
        }
        ScriptAction {
            script: {
                root.displayedMode = root.viewMode
                mainColumn.y = 32
            }
        }
        ParallelAnimation {
            NumberAnimation { target: mainColumn; property: "opacity"; to: 1.0; duration: 260; easing.type: Easing.OutCubic }
            NumberAnimation { target: mainColumn; property: "scale"; to: 1.0; duration: 280; easing.type: Easing.OutCubic }
            NumberAnimation { target: mainColumn; property: "y"; to: 20; duration: 280; easing.type: Easing.OutCubic }
        }
    }

    signal albumOpened(var albumId)
    signal albumPlayRequested(var albumId)
    signal albumFavoriteToggled(var albumId)

    readonly property int horizontalPad: Math.max(16, Math.min(36, Math.round(width * 0.032)))
    readonly property real innerWidth: Math.max(200, width - horizontalPad * 2)

    // Reserve ~164px horizontal room per shelf row so expanding a CD case (54 -> 210) never wraps
    readonly property int spinesPerRow: Math.max(2, Math.floor((innerWidth - 164) / 58))
    readonly property int gridColumns: Math.max(2, Math.floor((innerWidth + 16) / 184))
    readonly property real gridCardWidth: Math.floor((innerWidth - (gridColumns - 1) * 16) / gridColumns)

    function chunkAlbums(list, chunkSize) {
        var rows = []
        if (!list || list.length === 0) return rows
        var step = Math.max(1, chunkSize)
        for (var i = 0; i < list.length; i += step) {
            rows.push(list.slice(i, i + step))
        }
        return rows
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
            transformOrigin: Item.Top

            Repeater {
                model: root.groups

                Column {
                    id: groupBlock
                    required property var modelData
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
                            text: groupBlock.modelData.albums.length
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

                    // Mode A: 3D Physical CD Jewel-Case Bookshelf with Depth Ledge
                    Column {
                        visible: root.displayedMode === "shelf"
                        width: parent.width
                        spacing: 22

                        Repeater {
                            model: root.displayedMode === "shelf"
                                   ? root.chunkAlbums(groupBlock.modelData.albums, root.spinesPerRow)
                                   : []

                            Item {
                                id: shelfUnit
                                required property var modelData
                                width: parent.width
                                height: 220

                                // Realistic 3D Depth Bookshelf Plank sitting directly beneath the CD cases
                                Item {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    y: 178
                                    height: 40
                                    z: 1

                                    // Upper receding shelf deck surface (back dark -> front softly lit)
                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        height: 15
                                        radius: 2
                                        gradient: Gradient {
                                            GradientStop { position: 0.0; color: "#1A1B1F" }
                                            GradientStop { position: 0.65; color: "#24252B" }
                                            GradientStop { position: 1.0; color: "#2C2E35" }
                                        }
                                    }

                                    // Solid 7px front shelf lip edge
                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.topMargin: 15
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        height: 7
                                        radius: 2
                                        color: root.shelfPlankColor
                                        Behavior on color { ColorAnimation { duration: 420 } }

                                        // Top specular front-lip catch light
                                        Rectangle {
                                            anchors.top: parent.top
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            height: 1
                                            color: "#24FFFFFF"
                                        }
                                        // Underside dark edge
                                        Rectangle {
                                            anchors.bottom: parent.bottom
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            height: 1
                                            color: "#72000000"
                                        }
                                    }

                                    // Soft downward cabinet shadow cast beneath the shelf lip
                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.topMargin: 22
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        height: 18
                                        gradient: Gradient {
                                            GradientStop { position: 0.0; color: "#58000000" }
                                            GradientStop { position: 1.0; color: "#00000000" }
                                        }
                                    }
                                }

                                // Standing 3D CD Cases resting cleanly ON the shelf deck (z above shelf)
                                Row {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    y: 4
                                    height: 188
                                    spacing: 4
                                    leftPadding: 10
                                    z: 10

                                    Repeater {
                                        model: shelfUnit.modelData

                                        CdSpineItem {
                                            required property int index
                                            required property var modelData

                                            itemIndex: index
                                            albumId: modelData.albumId
                                            title: modelData.title
                                            artist: modelData.artist
                                            year: modelData.year
                                            coverUrl: modelData.coverUrl
                                            accentColor: modelData.accentColor
                                            isFavorite: modelData.isFavorite
                                            trackCount: modelData.trackCount

                                            onOpened: function(id) { root.albumOpened(id) }
                                            onPlayRequested: function(id) { root.albumPlayRequested(id) }
                                            onFavoriteToggled: function(id) { root.albumFavoriteToggled(id) }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Mode B: Clean Apple Music Flat Cover Grid
                    Grid {
                        visible: root.displayedMode === "grid"
                        width: parent.width
                        columns: root.gridColumns
                        columnSpacing: 16
                        rowSpacing: 22

                        Repeater {
                            model: root.displayedMode === "grid" ? groupBlock.modelData.albums : []

                            AlbumCard {
                                required property var modelData

                                width: root.gridCardWidth
                                height: root.gridCardWidth + 46

                                albumId: modelData.albumId
                                title: modelData.title
                                artist: modelData.artist
                                year: modelData.year
                                coverUrl: modelData.coverUrl
                                accentColor: modelData.accentColor
                                isFavorite: modelData.isFavorite
                                trackCount: modelData.trackCount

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
