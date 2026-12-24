import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

Item {
    id: root

    signal backRequested()
    signal openBookletRequested()

    readonly property bool narrowMode: width < 740
    readonly property int padH: narrowMode ? 18 : 36

    QtObject {
        id: detailCreamGroup
        property var meltedButton: null
    }

    // Pure deep charcoal surface (no full-screen gradient wash — artwork leads visually)
    Rectangle {
        anchors.fill: parent
        color: "#1B1C1F"
    }

    // Reusable cover + action block via clean responsive layout
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: root.padH
        anchors.rightMargin: root.padH
        anchors.topMargin: 18
        spacing: 20

        // Wide Layout (width >= 740): Left static artwork + info | Right sequential tracklist
        // Narrow Layout (width < 740): Top compact header | Bottom tracklist
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: root.narrowMode ? 1 : 2
            columnSpacing: 40
            rowSpacing: 18

            // Album Header & Actions Panel
            Item {
                Layout.preferredWidth: root.narrowMode ? -1 : 284
                Layout.maximumWidth: root.narrowMode ? 9999 : 300
                Layout.fillWidth: root.narrowMode
                Layout.preferredHeight: root.narrowMode ? narrowHeaderCol.implicitHeight : wideHeaderCol.implicitHeight
                Layout.alignment: Qt.AlignTop

                // Wide Sidebar Column
                ColumnLayout {
                    id: wideHeaderCol
                    visible: !root.narrowMode
                    width: parent.width
                    spacing: 16

                    Item {
                        Layout.preferredWidth: 280
                        Layout.preferredHeight: 280

                        Rectangle {
                            id: wideMask
                            anchors.fill: parent
                            radius: 8
                            visible: false
                            layer.enabled: true
                        }

                        Item {
                            id: wideCoverSrc
                            anchors.fill: parent
                            visible: false
                            layer.enabled: true

                            Rectangle {
                                anchors.fill: parent
                                color: "#2C2C2E"
                                SvgIcon {
                                    anchors.centerIn: parent
                                    name: "music-note"
                                    size: 56
                                    color: "#58FFFFFF"
                                    visible: appController.selectedAlbumCoverUrl === ""
                                }
                            }

                            Image {
                                anchors.fill: parent
                                source: appController.selectedAlbumCoverUrl
                                fillMode: Image.PreserveAspectCrop
                                mipmap: true
                                smooth: true
                                asynchronous: true
                                visible: appController.selectedAlbumCoverUrl !== ""
                            }
                        }

                        MultiEffect {
                            anchors.fill: parent
                            source: wideCoverSrc
                            maskEnabled: true
                            maskSource: wideMask
                            shadowEnabled: true
                            shadowColor: "#75000000"
                            shadowBlur: 0.65
                            shadowVerticalOffset: 10
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 8
                            color: "transparent"
                            border.width: 1
                            border.color: "#18FFFFFF"
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumTitle
                            color: "#F5F5F7"
                            font.pixelSize: 22
                            font.weight: Font.Bold
                            wrapMode: Text.Wrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumArtist
                            color: appController.selectedAccentColor
                            font.pixelSize: 15
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: appController.selectedAlbumMetaText
                            color: "#8E8E93"
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    Row {
                        Layout.fillWidth: true
                        spacing: 10
                        z: 20

                        Rectangle {
                            width: 118
                            height: 36
                            radius: 8
                            color: playAllMouse.containsMouse ? "#FFFFFF" : "#EBEBF0"

                            Row {
                                anchors.centerIn: parent
                                spacing: 7
                                SvgIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "play"
                                    size: 14
                                    color: "#141416"
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "播放"
                                    color: "#141416"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: playAllMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appController.playAlbumFromStart(appController.selectedAlbumId)
                            }
                        }

                        CreamButton {
                            baseWidth: 36
                            baseHeight: 36
                            meltedHeight: 60
                            iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                            label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                            iconSize: 17
                            iconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#D6D6DC"
                            activeIconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#FFFFFF"
                            active: appController.selectedAlbumFavorite
                            groupState: detailCreamGroup
                            onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                        }

                        CreamButton {
                            visible: appController.selectedBookletCount > 0
                            baseWidth: 36
                            baseHeight: 36
                            meltedHeight: 60
                            iconName: "booklet"
                            label: "内页 · " + appController.selectedBookletCount + " 页"
                            iconSize: 16
                            groupState: detailCreamGroup
                            onClicked: root.openBookletRequested()
                        }
                    }
                }

                // Narrow Compact Header (width < 740, works cleanly down to 380px)
                ColumnLayout {
                    id: narrowHeaderCol
                    visible: root.narrowMode
                    width: parent.width
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        Item {
                            Layout.preferredWidth: 108
                            Layout.preferredHeight: 108

                            Rectangle {
                                id: narrowMask
                                anchors.fill: parent
                                radius: 6
                                visible: false
                                layer.enabled: true
                            }

                            Item {
                                id: narrowCoverSrc
                                anchors.fill: parent
                                visible: false
                                layer.enabled: true

                                Rectangle {
                                    anchors.fill: parent
                                    color: "#2C2C2E"
                                    SvgIcon {
                                        anchors.centerIn: parent
                                        name: "music-note"
                                        size: 32
                                        color: "#58FFFFFF"
                                        visible: appController.selectedAlbumCoverUrl === ""
                                    }
                                }

                                Image {
                                    anchors.fill: parent
                                    source: appController.selectedAlbumCoverUrl
                                    fillMode: Image.PreserveAspectCrop
                                    mipmap: true
                                    smooth: true
                                    asynchronous: true
                                    visible: appController.selectedAlbumCoverUrl !== ""
                                }
                            }

                            MultiEffect {
                                anchors.fill: parent
                                source: narrowCoverSrc
                                maskEnabled: true
                                maskSource: narrowMask
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: 6
                                color: "transparent"
                                border.width: 1
                                border.color: "#18FFFFFF"
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumTitle
                                color: "#F5F5F7"
                                font.pixelSize: 18
                                font.weight: Font.Bold
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumArtist
                                color: appController.selectedAccentColor
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: appController.selectedAlbumMetaText
                                color: "#8E8E93"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                font.features: ({ "tnum": 1 })
                            }
                        }
                    }

                    Row {
                        Layout.fillWidth: true
                        spacing: 8
                        z: 20

                        Rectangle {
                            width: 108
                            height: 34
                            radius: 8
                            color: narrowPlayMouse.containsMouse ? "#FFFFFF" : "#EBEBF0"

                            Row {
                                anchors.centerIn: parent
                                spacing: 6
                                SvgIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "play"
                                    size: 13
                                    color: "#141416"
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "播放"
                                    color: "#141416"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: narrowPlayMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appController.playAlbumFromStart(appController.selectedAlbumId)
                            }
                        }

                        CreamButton {
                            baseWidth: 34
                            baseHeight: 34
                            meltedHeight: 58
                            iconName: appController.selectedAlbumFavorite ? "star-filled" : "star-outline"
                            label: appController.selectedAlbumFavorite ? "取消偏爱" : "偏爱专辑"
                            iconSize: 16
                            iconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#D6D6DC"
                            activeIconColor: appController.selectedAlbumFavorite ? "#F5C451" : "#FFFFFF"
                            active: appController.selectedAlbumFavorite
                            groupState: detailCreamGroup
                            onClicked: appController.toggleAlbumFavorite(appController.selectedAlbumId)
                        }

                        CreamButton {
                            visible: appController.selectedBookletCount > 0
                            baseWidth: 34
                            baseHeight: 34
                            meltedHeight: 58
                            iconName: "booklet"
                            label: "内页 · " + appController.selectedBookletCount + " 页"
                            iconSize: 16
                            groupState: detailCreamGroup
                            onClicked: root.openBookletRequested()
                        }
                    }
                }
            }

            // Strict Album-Order Tracklist with multi-disc DISC section headers
            ListView {
                id: trackListView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: trackModel
                spacing: 2
                bottomMargin: 104
                boundsBehavior: Flickable.StopAtBounds

                section.property: appController.selectedAlbumHasMultipleDiscs ? "discNumber" : ""
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: trackListView.width - 4
                    height: 32

                    RowLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 5
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        Text {
                            text: "DISC " + section
                            color: "#76767E"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.5
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#12FFFFFF"
                        }
                    }
                }

                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }

                delegate: Rectangle {
                    id: trackRow
                    required property int index
                    required property var trackId
                    required property int discNumber
                    required property int trackNumber
                    required property string title
                    required property string artist
                    required property string durationText
                    required property string qualityBadge
                    required property bool isLoved
                    required property bool isPlayingTrack

                    width: trackListView.width - 4
                    height: 48
                    radius: 8
                    color: isPlayingTrack
                           ? "#18FFFFFF"
                           : (rowMouse.containsMouse ? "#0EFFFFFF" : "transparent")
                    Behavior on color { ColorAnimation { duration: 120 } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 12

                        // Track number or active SVG play/pause indicator
                        Item {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24

                            SvgIcon {
                                anchors.centerIn: parent
                                visible: trackRow.isPlayingTrack
                                name: appController.isPlaying ? "pause" : "play"
                                size: 13
                                color: appController.selectedAccentColor
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: !trackRow.isPlayingTrack
                                text: trackRow.trackNumber > 0 ? trackRow.trackNumber : (trackRow.index + 1)
                                color: "#76767E"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                font.features: ({ "tnum": 1 })
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: trackRow.title
                                color: trackRow.isPlayingTrack ? "#FFFFFF" : "#ECECF0"
                                font.pixelSize: 13
                                font.weight: trackRow.isPlayingTrack ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: trackRow.artist
                                color: "#8E8E93"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                visible: trackRow.artist !== appController.selectedAlbumArtist
                            }
                        }

                        // Subtle lossless text (hidden in very narrow windows)
                        Text {
                            visible: !root.narrowMode && trackRow.qualityBadge !== ""
                            text: trackRow.qualityBadge
                            color: "#6C6C72"
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }

                        // Single-track love SVG
                        Item {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28

                            SvgIcon {
                                anchors.centerIn: parent
                                name: trackRow.isLoved ? "heart-filled" : "heart-outline"
                                size: 14
                                color: trackRow.isLoved ? "#FA4B66" : "#8E8E93"
                                opacity: (trackRow.isLoved || rowMouse.containsMouse) ? 1.0 : 0.0
                                Behavior on opacity { NumberAnimation { duration: 140 } }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    mouse.accepted = true
                                    appController.toggleTrackLoved(trackRow.trackId)
                                }
                            }
                        }

                        Text {
                            Layout.preferredWidth: 42
                            horizontalAlignment: Text.AlignRight
                            text: trackRow.durationText
                            color: "#8E8E93"
                            font.pixelSize: 12
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        z: -1
                        onClicked: {
                            if (trackRow.isPlayingTrack) {
                                appController.togglePlayPause()
                            } else {
                                appController.playAlbumAtTrack(appController.selectedAlbumId, trackRow.index)
                            }
                        }
                    }
                }
            }
        }
    }
}
