import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window

Window {
    id: deskWindow

    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visible: appController.desktopLyricEnabled && appController.hasActivePlayback

    width: appController.desktopLyricWidth
    height: Math.max(132, contentColumn.implicitHeight + 56)
    minimumWidth: 360
    maximumWidth: 1600
    minimumHeight: 112

    property bool _initializedGeometry: false
    readonly property bool _hovered: !appController.desktopLyricLocked && rootHover.hovered

    function applyClickThrough() {
        if (deskWindow.visible) {
            windowHelper.setClickThrough(deskWindow, appController.desktopLyricLocked)
        }
    }

    function restorePositionIfNeeded() {
        if (_initializedGeometry) return
        _initializedGeometry = true
        if (appController.desktopLyricX >= 0 && appController.desktopLyricY >= 0) {
            deskWindow.x = appController.desktopLyricX
            deskWindow.y = appController.desktopLyricY
        } else {
            deskWindow.x = Math.round((Screen.desktopAvailableWidth - deskWindow.width) / 2)
            deskWindow.y = Math.round(Screen.desktopAvailableHeight - deskWindow.height - 72)
        }
    }

    Component.onCompleted: {
        restorePositionIfNeeded()
        Qt.callLater(applyClickThrough)
    }

    onVisibleChanged: {
        if (visible) {
            restorePositionIfNeeded()
            Qt.callLater(applyClickThrough)
        }
    }

    onXChanged: {
        if (_initializedGeometry && visible) {
            appController.saveDesktopLyricGeometry(deskWindow.x, deskWindow.y, deskWindow.width)
        }
    }
    onYChanged: {
        if (_initializedGeometry && visible) {
            appController.saveDesktopLyricGeometry(deskWindow.x, deskWindow.y, deskWindow.width)
        }
    }
    onWidthChanged: {
        if (_initializedGeometry && visible) {
            appController.saveDesktopLyricGeometry(deskWindow.x, deskWindow.y, deskWindow.width)
        }
    }

    Connections {
        target: appController
        function onUiPreferencesChanged() {
            Qt.callLater(deskWindow.applyClickThrough)
        }
    }

    FrameAnimation {
        running: deskWindow.visible && appController.isPlaying
        onTriggered: appController.syncLyricClock()
    }

    Item {
        id: rootItem
        anchors.fill: parent

        HoverHandler { id: rootHover }

        // Frosted charcoal backdrop appears ONLY when mouse hovers (and window is unlocked)
        Rectangle {
            anchors.fill: parent
            radius: 14
            color: "#D8161619"
            border.width: 1
            border.color: "#28FFFFFF"
            opacity: deskWindow._hovered ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        }

        // Drag area across the whole window when unlocked
        MouseArea {
            anchors.fill: parent
            enabled: !appController.desktopLyricLocked
            cursorShape: Qt.SizeAllCursor
            onPressed: deskWindow.startSystemMove()
        }

        // Left & right edge resize handles (when unlocked)
        MouseArea {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 10
            enabled: !appController.desktopLyricLocked
            cursorShape: Qt.SizeHorCursor
            onPressed: deskWindow.startSystemResize(Qt.LeftEdge)
        }
        MouseArea {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 10
            enabled: !appController.desktopLyricLocked
            cursorShape: Qt.SizeHorCursor
            onPressed: deskWindow.startSystemResize(Qt.RightEdge)
        }

        // Hover control toolbar (100% SVG icons + clean A-/A+/译/音)
        Row {
            id: controlBar
            anchors.top: parent.top
            anchors.topMargin: 8
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            z: 5
            opacity: deskWindow._hovered ? 1.0 : 0.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 150 } }

            component IconBtn: Rectangle {
                id: ib
                property string iconName: ""
                property string label: ""
                property bool active: false
                property bool enabledBtn: true
                signal clicked()

                width: ib.iconName !== "" ? 28 : Math.max(28, btnTxt.implicitWidth + 14)
                height: 26
                radius: 7
                color: ib.active
                       ? "#32FFFFFF"
                       : (ibMouse.containsMouse && ib.enabledBtn ? "#24FFFFFF" : "#12FFFFFF")
                border.width: 1
                border.color: ib.active ? "#48FFFFFF" : "#1CFFFFFF"
                opacity: ib.enabledBtn ? 1.0 : 0.38

                SvgIcon {
                    anchors.centerIn: parent
                    visible: ib.iconName !== ""
                    name: ib.iconName
                    size: 14
                    color: "#F2F2F7"
                }

                Text {
                    id: btnTxt
                    anchors.centerIn: parent
                    visible: ib.iconName === ""
                    text: ib.label
                    color: "#F2F2F7"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: ibMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: ib.enabledBtn
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ib.clicked()
                }
            }

            IconBtn {
                iconName: "prev"
                enabledBtn: appController.canGoPrevious || appController.positionMs > 3000
                onClicked: appController.previousTrack()
            }
            IconBtn {
                iconName: appController.isPlaying ? "pause" : "play"
                onClicked: appController.togglePlayPause()
            }
            IconBtn {
                iconName: "next"
                enabledBtn: appController.canGoNext
                onClicked: appController.nextTrack()
            }
            IconBtn {
                label: "A-"
                onClicked: appController.desktopLyricFontSize = appController.desktopLyricFontSize - 2
            }
            IconBtn {
                label: "A+"
                onClicked: appController.desktopLyricFontSize = appController.desktopLyricFontSize + 2
            }
            IconBtn {
                visible: lyricModel.hasTranslation
                label: "译"
                active: appController.showTranslation
                onClicked: appController.showTranslation = !appController.showTranslation
            }
            IconBtn {
                visible: lyricModel.hasRomaji
                label: "音"
                active: appController.showRomaji
                onClicked: appController.showRomaji = !appController.showRomaji
            }
            IconBtn {
                iconName: "lock"
                onClicked: appController.desktopLyricLocked = true
            }
            IconBtn {
                iconName: "win-close"
                onClicked: appController.desktopLyricEnabled = false
            }
        }

        // Lyric display content with crisp sharp outline + soft shadow (legible on any wallpaper)
        Item {
            id: lyricStage
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 38
            anchors.bottom: parent.bottom
            anchors.leftMargin: 20
            anchors.rightMargin: 20

            Column {
                id: contentColumn
                anchors.centerIn: parent
                width: parent.width
                spacing: 4

                // Optional Romaji above main line
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    visible: appController.showRomaji && lyricModel.activeLineRomaji !== "" && !lyricModel.activeLineIsInterlude
                    text: lyricModel.activeLineRomaji
                    color: "#D8E0EB"
                    font.pixelSize: Math.max(11, Math.round(appController.desktopLyricFontSize * 0.44))
                    font.weight: Font.Medium
                    style: Text.Outline
                    styleColor: "#CC000000"
                    elide: Text.ElideRight
                }

                // Interlude breathing dots
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10
                    visible: lyricModel.activeLineIsInterlude
                    height: appController.desktopLyricFontSize + 10

                    Repeater {
                        model: 3
                        Rectangle {
                            required property int index
                            anchors.verticalCenter: parent.verticalCenter
                            readonly property real phase: Math.max(0, Math.min(1, lyricModel.activeLineProgress * 3.0 - index))
                            width: 10
                            height: 10
                            radius: 5
                            color: "#FFFFFF"
                            border.width: 1
                            border.color: "#B0000000"
                            opacity: 0.35 + 0.65 * phase
                            scale: 0.85 + 0.25 * phase
                        }
                    }
                }

                // Apple Music style word-by-word sweep with gentle character enlarge + float
                Flow {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, implicitWidth)
                    visible: !lyricModel.activeLineIsInterlude && lyricModel.activeLineWords.length > 0
                    spacing: 0

                    Repeater {
                        model: lyricModel.activeLineWords

                        Item {
                            id: dWordSlot
                            required property var modelData
                            readonly property real wordProgress: {
                                var pos = lyricModel.currentPositionMs
                                var s = modelData.startMs
                                var e = modelData.endMs
                                if (pos <= s) return 0.0
                                if (pos >= e || e <= s) return 1.0
                                return (pos - s) / (e - s)
                            }
                            readonly property real maxScaleDelta: (modelData.text.trim().length <= 2) ? 0.11 : 0.07
                            readonly property real targetLift: {
                                if (wordProgress <= 0.0) return 0.0
                                if (wordProgress >= 1.0) return 0.12
                                var attack = Math.sin(Math.min(1.0, wordProgress / 0.28) * Math.PI * 0.5)
                                var tail = wordProgress > 0.80 ? (1.0 - ((wordProgress - 0.80) / 0.20) * 0.40) : 1.0
                                return attack * tail
                            }
                            property real smoothLift: targetLift
                            Behavior on smoothLift {
                                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                            }

                            width: baseWordText.implicitWidth
                            height: baseWordText.implicitHeight + 5
                            z: (wordProgress > 0.0 && wordProgress < 1.0) ? 20 : 1

                            Item {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: baseWordText.implicitHeight
                                transformOrigin: Item.Bottom
                                scale: 1.0 + dWordSlot.maxScaleDelta * dWordSlot.smoothLift
                                y: -2.8 * dWordSlot.smoothLift

                                Text {
                                    id: baseWordText
                                    text: dWordSlot.modelData.text
                                    color: "#C8FFFFFF"
                                    font.pixelSize: appController.desktopLyricFontSize
                                    font.weight: Font.Bold
                                    style: Text.Outline
                                    styleColor: "#E8000000"
                                }

                                Item {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: baseWordText.implicitWidth * dWordSlot.wordProgress
                                    clip: true

                                    Text {
                                        text: dWordSlot.modelData.text
                                        color: Qt.lighter(appController.playingAccentColor, 1.32)
                                        font.pixelSize: appController.desktopLyricFontSize
                                        font.weight: Font.Bold
                                        style: Text.Outline
                                        styleColor: "#F0000000"
                                    }
                                }
                            }
                        }
                    }
                }

                // Standard line text
                Text {
                    id: mainLineText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    visible: !lyricModel.activeLineIsInterlude && lyricModel.activeLineWords.length === 0
                    text: {
                        if (lyricModel.activeLineText !== "") return lyricModel.activeLineText
                        if (lyricModel.isInstrumental) return appController.playingTrackTitle + "  ·  纯音乐"
                        return appController.playingTrackTitle + "  —  " + appController.playingTrackArtist
                    }
                    color: "#FFFFFF"
                    font.pixelSize: appController.desktopLyricFontSize
                    font.weight: Font.Bold
                    style: Text.Outline
                    styleColor: "#EB000000"
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }

                // Translation or next line preview
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    readonly property string subLine: {
                        if (appController.showTranslation && lyricModel.activeLineTranslation !== "") {
                            return lyricModel.activeLineTranslation
                        }
                        if (!lyricModel.activeLineIsInterlude && lyricModel.nextLineText !== "") {
                            return lyricModel.nextLineText
                        }
                        return ""
                    }
                    visible: subLine !== ""
                    text: subLine
                    color: (appController.showTranslation && lyricModel.activeLineTranslation !== "")
                           ? "#EEF4FC"
                           : "#B8D0DCEB"
                    font.pixelSize: Math.max(13, Math.round(appController.desktopLyricFontSize * 0.62))
                    font.weight: Font.DemiBold
                    style: Text.Outline
                    styleColor: "#DF000000"
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }

            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: "#B0000000"
                shadowBlur: 0.45
                shadowVerticalOffset: 2
            }
        }
    }
}
