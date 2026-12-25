import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window

Window {
    id: deskWindow

    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visible: appController.desktopLyricEnabled && appController.hasActivePlayback

    // Deterministic fixed height derived strictly from font size (window NEVER jumps between lines!)
    readonly property int _romajiSlotH: (appController.showRomaji && lyricModel.hasRomaji)
                                        ? Math.max(18, Math.round(appController.desktopLyricFontSize * 0.62))
                                        : 0
    readonly property int _mainSlotH: Math.round(appController.desktopLyricFontSize * 1.48) + 10
    readonly property int _subSlotH: Math.max(22, Math.round(appController.desktopLyricFontSize * 0.88))

    width: appController.desktopLyricWidth
    height: Math.max(136, 44 + _romajiSlotH + _mainSlotH + _subSlotH + 20)
    minimumWidth: 360
    maximumWidth: 1600
    minimumHeight: 118

    property bool _initializedGeometry: false
    property bool _wordSweepShaderReady: false
    property real animClockSec: 0.0
    property real _settleRemaining: 0.0

    signal physicsTick(real dt, real clockSec)

    readonly property bool _hovered: !appController.desktopLyricLocked && rootHover.hovered
    // Dedicated reactive mirror so applyClickThrough ONLY fires when locked boolean actually changes,
    // NEVER during drag/resize uiPreferencesChanged pixel storms!
    readonly property bool _lockedState: appController.desktopLyricLocked
    readonly property color _activeHighlightColor: Qt.lighter(appController.playingAccentColor, 1.34)

    function requestPhysicsWake(durationSec) {
        if (durationSec > _settleRemaining) {
            _settleRemaining = durationSec
        }
    }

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
            requestPhysicsWake(0.8)
            Qt.callLater(applyClickThrough)
        }
    }

    on_LockedStateChanged: {
        Qt.callLater(applyClickThrough)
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
        function onPlaybackStateChanged() {
            deskWindow.requestPhysicsWake(0.9)
        }
    }

    Connections {
        target: lyricModel
        function onActiveLineChanged() {
            if (deskWindow.visible) {
                lineTransitionAnim.restart()
                deskWindow.requestPhysicsWake(0.9)
            }
        }
        function onDocumentChanged() {
            if (deskWindow.visible) {
                lineTransitionAnim.restart()
                deskWindow.requestPhysicsWake(0.8)
            }
        }
    }

    // Centralized VSync 60fps clock + 2nd-order spring integrator (0% CPU when paused & settled)
    FrameAnimation {
        running: deskWindow.visible && (appController.isPlaying || deskWindow._settleRemaining > 0.0)
        onTriggered: {
            var dt = Math.min(Math.max(frameTime, 0.001), 0.033)
            deskWindow.animClockSec += dt
            if (!appController.isPlaying && deskWindow._settleRemaining > 0.0) {
                deskWindow._settleRemaining = Math.max(0.0, deskWindow._settleRemaining - dt)
            }
            if (appController.isPlaying) {
                appController.syncLyricClock()
            }
            deskWindow.physicsTick(dt, deskWindow.animClockSec)
        }
    }

    Item {
        id: rootItem
        anchors.fill: parent

        HoverHandler { id: rootHover }

        // Lightweight 2x2 shader probe with safe graceful fallback if .qsb is absent
        Rectangle {
            width: 2
            height: 2
            opacity: 0.001
            color: "#01FFFFFF"
            visible: deskWindow.visible
            layer.enabled: true
            layer.samplerName: "uSource"
            layer.effect: ShaderEffect {
                property variant uSource
                property real uProgress: 0.5
                property real uGlowStrength: 0.2
                property color uActiveColor: "#FFFFFF"
                property color uBaseColor: "#00FFFFFF"
                property vector2d uTexelSize: Qt.vector2d(0.02, 0.02)
                fragmentShader: "qrc:/shaders/lyric_word_sweep.frag.qsb"
                Component.onCompleted: deskWindow._wordSweepShaderReady = (status === ShaderEffect.Compiled)
                onStatusChanged: deskWindow._wordSweepShaderReady = (status === ShaderEffect.Compiled)
            }
        }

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

        // Lyric display stage (visible:true always; crisp outline + soft shadow legible on any wallpaper)
        Item {
            id: lyricStage
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 38
            anchors.bottom: parent.bottom
            anchors.leftMargin: 20
            anchors.rightMargin: 20

            // 180ms smooth line-change fade + gentle upward slide
            property real _lineFade: 1.0
            property real _lineSlideY: 0.0

            ParallelAnimation {
                id: lineTransitionAnim
                NumberAnimation {
                    target: lyricStage
                    property: "_lineFade"
                    from: 0.0
                    to: 1.0
                    duration: 180
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: lyricStage
                    property: "_lineSlideY"
                    from: 8.0
                    to: 0.0
                    duration: 180
                    easing.type: Easing.OutCubic
                }
            }

            Column {
                id: contentColumn
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 4
                opacity: lyricStage._lineFade
                transform: Translate { y: lyricStage._lineSlideY }

                // Optional Romaji above main line
                Text {
                    width: parent.width
                    height: deskWindow._romajiSlotH
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    visible: deskWindow._romajiSlotH > 0
                    text: (!lyricModel.activeLineIsInterlude && lyricModel.activeLineRomaji !== "")
                          ? lyricModel.activeLineRomaji
                          : ""
                    color: "#D8E0EB"
                    font.pixelSize: Math.max(11, Math.round(appController.desktopLyricFontSize * 0.44))
                    font.weight: Font.Medium
                    style: Text.Outline
                    styleColor: "#CC000000"
                    elide: Text.ElideRight
                }

                // Fixed-height main line slot (Interlude orbs OR word-by-word Row OR standard Text)
                Item {
                    id: mainSlot
                    width: parent.width
                    height: deskWindow._mainSlotH

                    // Living breathing interlude orbs (sine phase wave + anticipation)
                    Item {
                        id: deskInterlude
                        anchors.centerIn: parent
                        width: 90
                        height: parent.height
                        visible: lyricModel.activeLineIsInterlude

                        readonly property real rawAntic: lyricModel.activeLineProgress > 0.85
                                                         ? Math.max(0.0, Math.min(1.0, (lyricModel.activeLineProgress - 0.85) / 0.15))
                                                         : 0.0
                        readonly property real anticipation: rawAntic * rawAntic * (3.0 - 2.0 * rawAntic)
                        readonly property real orbStep: 20.0 * (1.0 - 0.48 * anticipation)

                        Repeater {
                            model: 3
                            Rectangle {
                                required property int index
                                readonly property real wave: 0.5 + 0.5 * Math.sin(deskWindow.animClockSec * 2.6 - index * 0.95)
                                readonly property real antic: deskInterlude.anticipation
                                x: deskInterlude.width * 0.5 + (index - 1) * deskInterlude.orbStep - width * 0.5
                                y: (deskInterlude.height - height) * 0.5
                                width: 10
                                height: 10
                                radius: 5
                                color: "#FFFFFF"
                                border.width: 1
                                border.color: "#B0000000"
                                opacity: (0.40 + 0.60 * wave) * (1.0 - 0.52 * antic)
                                scale: (0.82 + 0.28 * wave) * (1.0 - 0.40 * antic)
                            }
                        }
                    }

                    // FIX FATAL BUG #2: Clipped horizontal container + centered Row (ZERO Flow width binding loop!)
                    Item {
                        id: wordLineClip
                        anchors.fill: parent
                        visible: !lyricModel.activeLineIsInterlude && lyricModel.activeLineWords.length > 0
                        clip: true

                        Row {
                            id: wordLineRow
                            anchors.verticalCenter: parent.verticalCenter
                            // Perfectly centered when line fits; smoothly follows singing position when wider
                            x: width <= wordLineClip.width
                               ? Math.round((wordLineClip.width - width) * 0.5)
                               : Math.round(Math.max(wordLineClip.width - width,
                                                     Math.min(0, wordLineClip.width * 0.5 - width * lyricModel.activeLineProgress)))
                            Behavior on x { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                            spacing: 0

                            Repeater {
                                model: (!lyricModel.activeLineIsInterlude && lyricModel.activeLineWords.length > 0)
                                       ? lyricModel.activeLineWords
                                       : []

                                Item {
                                    id: dWordSlot
                                    required property var modelData

                                    readonly property real durMs: Math.max(70, modelData.endMs - modelData.startMs)
                                    readonly property real wordProgress: {
                                        var pos = lyricModel.currentPositionMs
                                        var s = modelData.startMs
                                        var e = modelData.endMs
                                        if (pos <= s) return 0.0
                                        if (pos >= e || e <= s) return 1.0
                                        return (pos - s) / (e - s)
                                    }
                                    readonly property bool isShortCjk: {
                                        var t = modelData.text.trim()
                                        return t.length > 0 && t.length <= 2 && t.charCodeAt(0) >= 0x2E80
                                    }
                                    // +10% CJK / +6% Latin gentle spring enlarge
                                    readonly property real maxScaleDelta: isShortCjk ? 0.10 : 0.06
                                    readonly property real targetLift: {
                                        if (wordProgress <= 0.0) return 0.0
                                        if (wordProgress >= 1.0) return 0.05
                                        var attack = Math.min(1.0, wordProgress / 0.18)
                                        var tail = wordProgress > 0.84 ? (1.0 - ((wordProgress - 0.84) / 0.16) * 0.28) : 1.0
                                        return attack * tail
                                    }
                                    readonly property real targetGlow: {
                                        if (wordProgress <= 0.0) return 0.0
                                        if (wordProgress >= 1.0) return 0.04
                                        var attack = Math.min(1.0, wordProgress / 0.16)
                                        var peak = durMs >= 540 ? 0.90 : 0.65
                                        return peak * attack
                                    }

                                    // Explicit 2nd-order damped spring (stiffness=280, damping=20, NO Behavior inside 60fps loop!)
                                    property real springLift: 0.0
                                    property real springLiftVel: 0.0
                                    property real springGlow: 0.0
                                    property real springGlowVel: 0.0

                                    readonly property bool needsSweepShader: (wordProgress > 0.001 && wordProgress < 0.999) || springGlow > 0.015

                                    Connections {
                                        target: deskWindow
                                        enabled: deskWindow.visible
                                        function onPhysicsTick(dt) {
                                            var tl = dWordSlot.targetLift
                                            var tg = dWordSlot.targetGlow
                                            if (Math.abs(tl - dWordSlot.springLift) > 0.0006 || Math.abs(dWordSlot.springLiftVel) > 0.0008 ||
                                                Math.abs(tg - dWordSlot.springGlow) > 0.0006 || Math.abs(dWordSlot.springGlowVel) > 0.0008) {
                                                var steps = dt > 0.017 ? 2 : 1
                                                var h = dt / steps
                                                for (var i = 0; i < steps; ++i) {
                                                    var al = 280.0 * (tl - dWordSlot.springLift) - 20.0 * dWordSlot.springLiftVel
                                                    dWordSlot.springLiftVel += al * h
                                                    dWordSlot.springLift += dWordSlot.springLiftVel * h

                                                    var ag = 240.0 * (tg - dWordSlot.springGlow) - 22.0 * dWordSlot.springGlowVel
                                                    dWordSlot.springGlowVel += ag * h
                                                    dWordSlot.springGlow += dWordSlot.springGlowVel * h
                                                }
                                            } else if (dWordSlot.springLift !== tl || dWordSlot.springGlow !== tg) {
                                                dWordSlot.springLift = tl
                                                dWordSlot.springLiftVel = 0.0
                                                dWordSlot.springGlow = tg
                                                dWordSlot.springGlowVel = 0.0
                                            }
                                        }
                                    }

                                    width: baseWordText.implicitWidth
                                    height: baseWordText.implicitHeight + 6
                                    z: (wordProgress > 0.0 && wordProgress < 1.0) ? 20 : 1

                                    Item {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: baseWordText.implicitHeight
                                        transformOrigin: Item.Bottom
                                        scale: 1.0 + dWordSlot.maxScaleDelta * Math.max(0.0, dWordSlot.springLift)
                                        // Translate transform eliminates anchors.bottom vs y: conflict!
                                        transform: Translate {
                                            y: -2.8 * Math.max(0.0, dWordSlot.springLift)
                                        }

                                        // Crisp outlined base glyph for high legibility on any bright/dark wallpaper
                                        Text {
                                            id: baseWordText
                                            text: dWordSlot.modelData.text
                                            color: dWordSlot.wordProgress >= 0.999
                                                   ? deskWindow._activeHighlightColor
                                                   : "#D0FFFFFF"
                                            font.pixelSize: appController.desktopLyricFontSize
                                            font.weight: Font.Bold
                                            style: Text.Outline
                                            styleColor: "#EA000000"
                                        }

                                        // Liquid feathered sweep + soft bloom overlay when shader compiled
                                        Item {
                                            visible: deskWindow._wordSweepShaderReady && dWordSlot.needsSweepShader
                                            x: -5
                                            y: -5
                                            width: parent.width + 10
                                            height: parent.height + 10

                                            layer.enabled: visible
                                            layer.smooth: true
                                            layer.samplerName: "uSource"
                                            layer.effect: ShaderEffect {
                                                property variant uSource
                                                property real uProgress: dWordSlot.wordProgress
                                                property real uGlowStrength: Math.max(0.0, dWordSlot.springGlow * 0.55)
                                                property color uActiveColor: deskWindow._activeHighlightColor
                                                property color uBaseColor: "#00FFFFFF"
                                                property vector2d uTexelSize: Qt.vector2d(1.0 / Math.max(1.0, width), 1.0 / Math.max(1.0, height))
                                                fragmentShader: "qrc:/shaders/lyric_word_sweep.frag.qsb"
                                            }

                                            Text {
                                                anchors.centerIn: parent
                                                text: dWordSlot.modelData.text
                                                color: "#FFFFFF"
                                                font.pixelSize: appController.desktopLyricFontSize
                                                font.weight: Font.Bold
                                            }
                                        }

                                        // Graceful crisp highlight fallback when shader is unavailable
                                        Item {
                                            visible: !deskWindow._wordSweepShaderReady &&
                                                     dWordSlot.wordProgress > 0.001 && dWordSlot.wordProgress < 0.999
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: baseWordText.implicitWidth * dWordSlot.wordProgress
                                            clip: true

                                            Text {
                                                text: dWordSlot.modelData.text
                                                color: deskWindow._activeHighlightColor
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
                    }

                    // Standard single-line text (when no word timings)
                    Text {
                        id: mainLineText
                        anchors.fill: parent
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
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
                }

                // Translation or next line preview (fixed height slot so layout never shifts)
                Text {
                    width: parent.width
                    height: deskWindow._subSlotH
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    readonly property string subLine: {
                        if (appController.showTranslation && lyricModel.activeLineTranslation !== "") {
                            return lyricModel.activeLineTranslation
                        }
                        if (!lyricModel.activeLineIsInterlude && lyricModel.nextLineText !== "") {
                            return lyricModel.nextLineText
                        }
                        return ""
                    }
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
