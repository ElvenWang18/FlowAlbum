import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "../theme"

Item {
    id: root

    property var themeSpec: Theme.spec(appController.themeId)
    property bool opened: false
    signal closeRequested()

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property color curveAccent: themeSpec ? themeSpec.accent : "#EAEAF0"
    readonly property color panelBg: themeSpec ? themeSpec.surfacePanel : "#F61B1D22"
    readonly property color cardInsetBg: lightSurface ? "#EFECE6" : "#121317"
    readonly property color controlBg: lightSurface ? "#0D191A1E" : "#14FFFFFF"
    readonly property color controlHoverBg: lightSurface ? "#18191A1E" : "#22FFFFFF"
    readonly property color controlActiveBg: lightSurface ? "#FFFFFF" : "#2CFFFFFF"

    visible: opacity > 0.01
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

    readonly property bool narrowMode: width < 680

    // Theme-aware dropdown selector (works seamlessly on BOTH Dark and Light Gallery themes)
    component ThemeDropdown : Item {
        id: dd
        property var model: []
        property string displayText: ""
        signal activated(int index)

        implicitHeight: 28
        height: 28

        Rectangle {
            anchors.fill: parent
            radius: 7
            color: ddMouse.containsMouse || ddPopup.visible
                   ? root.controlHoverBg
                   : root.controlBg
            border.width: 1
            border.color: ddPopup.visible
                          ? (root.themeSpec ? root.themeSpec.borderHighlight : "#34FFFFFF")
                          : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")
            Behavior on color { ColorAnimation { duration: 130 } }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 6

                Text {
                    Layout.fillWidth: true
                    text: dd.displayText
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#E5E5EA"
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                SvgIcon {
                    name: "chevron-down"
                    size: 12
                    color: ddMouse.containsMouse
                           ? (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                           : (root.themeSpec ? root.themeSpec.iconDefault : "#8E8E93")
                }
            }

            MouseArea {
                id: ddMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: ddPopup.visible ? ddPopup.close() : ddPopup.open()
            }
        }

        Popup {
            id: ddPopup
            y: dd.height + 5
            width: Math.max(dd.width, 168)
            implicitHeight: Math.min(ddList.contentHeight + 10, 280)
            padding: 5
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

            background: Rectangle {
                radius: 10
                color: root.themeSpec ? root.themeSpec.surfaceRaised : "#F624262E"
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#26FFFFFF"
            }

            contentItem: ListView {
                id: ddList
                clip: true
                implicitHeight: contentHeight
                model: dd.model
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds

                ScrollIndicator.vertical: ScrollIndicator {}

                delegate: Rectangle {
                    required property int index
                    required property string modelData
                    readonly property bool isCurrent: modelData === dd.displayText
                    width: ddList.width
                    height: 30
                    radius: 6
                    color: itemM.containsMouse
                           ? root.controlHoverBg
                           : (isCurrent ? root.controlBg : "transparent")

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 7

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 5
                            height: 5
                            radius: 2.5
                            color: root.curveAccent
                            opacity: isCurrent ? 1.0 : 0.0
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(40, parent.width - 14)
                            text: modelData
                            color: isCurrent
                                   ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                   : (root.themeSpec ? root.themeSpec.textSecondary : "#C8C8CE")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: isCurrent ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                    }

                    MouseArea {
                        id: itemM
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            dd.activated(index)
                            ddPopup.close()
                        }
                    }
                }
            }
        }
    }

    // Dim backdrop (click outside to dismiss)
    Rectangle {
        anchors.fill: parent
        color: root.lightSurface ? "#5E191A1E" : "#A80B0C10"

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    // Soft elevation drop shadow behind the modal console
    Item {
        anchors.centerIn: parent
        width: panel.width + 96
        height: panel.height + 96
        scale: panel.scale
        opacity: root.lightSurface ? 0.36 : 0.72

        Item {
            id: panelShadowStage
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 14
                width: panel.width
                height: panel.height
                radius: 14
                color: root.themeSpec ? root.themeSpec.shadowColor : "#A8000000"
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: panelShadowStage
            blurEnabled: true
            blurMax: 44
            blur: 0.85
        }
    }

    // Main EQ Console Surface
    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 760)
        height: Math.min(parent.height - 44, 566)
        radius: 14
        color: root.panelBg
        border.width: 1
        border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#22FFFFFF"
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

        // Swallow backdrop clicks inside panel
        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            // Header: Power Switch + Title + Channel A/B + GEQ/PEQ + Presets + Close
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Bypass / Enable toggle pill
                Rectangle {
                    width: 44
                    height: 24
                    radius: 12
                    color: eqController.enabled
                           ? root.curveAccent
                           : (root.lightSurface ? "#CBC6BC" : "#2C2E34")
                    Behavior on color { ColorAnimation { duration: 160 } }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        y: 3
                        x: eqController.enabled ? 23 : 3
                        color: (eqController.enabled && !root.lightSurface && root.themeSpec && root.themeSpec.id === "classic")
                               ? "#16171A"
                               : "#FFFFFF"
                        Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: eqController.enabled = !eqController.enabled
                    }
                }

                Text {
                    text: "均衡器"
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                    font.family: Theme.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                // Channel A / B selector
                Rectangle {
                    visible: audioOutputController.dualOutputEnabled || eqController.editingChannel === 1
                    width: 108
                    height: 28
                    radius: 8
                    color: root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1AFFFFFF"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.editingChannel === 0 ? root.controlActiveBg : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "通道 A"
                                color: eqController.editingChannel === 0
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.editingChannel = 0
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.editingChannel === 1 ? root.controlActiveBg : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "通道 B"
                                color: eqController.editingChannel === 1
                                       ? (root.themeSpec ? root.themeSpec.accentSoft : "#8CC4FF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.editingChannel = 1
                            }
                        }
                    }
                }

                // GEQ / PEQ segmented switcher
                Rectangle {
                    width: 128
                    height: 28
                    radius: 8
                    color: root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1AFFFFFF"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.mode === "geq" ? root.controlActiveBg : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "10 段"
                                color: eqController.mode === "geq"
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.mode = "geq"
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.mode === "peq" ? root.controlActiveBg : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "PEQ"
                                color: eqController.mode === "peq"
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.mode = "peq"
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // Theme-aware Preset Selector
                ThemeDropdown {
                    id: presetCombo
                    Layout.preferredWidth: root.narrowMode ? 120 : 164
                    model: eqController.presetNames
                    displayText: eqController.activePreset
                    onActivated: function(idx) {
                        eqController.applyPreset(eqController.presetNames[idx])
                    }
                }

                // Save custom preset
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    color: saveMouse.containsMouse ? root.controlHoverBg : root.controlBg
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "folder-plus"
                        size: 14
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#DCDCE2"
                    }
                    MouseArea {
                        id: saveMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            saveNameInput.text = eqController.activePresetBuiltIn ? "" : eqController.activePreset
                            savePresetPopup.open()
                        }
                    }
                }

                // Reset flat
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    color: resetMouse.containsMouse ? root.controlHoverBg : root.controlBg
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "refresh"
                        size: 14
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#DCDCE2"
                    }
                    MouseArea {
                        id: resetMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: eqController.resetFlat()
                    }
                }

                // Close
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    color: closeMouse.containsMouse ? root.controlHoverBg : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "win-close"
                        size: 13
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#C8C8CE"
                    }
                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }
            }

            // Real-time 20 Hz .. 20 kHz Logarithmic Magnitude Response Graph
            // with smooth vertical feathered gradient fill + luminous 0dB axis + PEQ band anchor dots!
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 146
                radius: 10
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"
                clip: true

                Canvas {
                    id: curveCanvas
                    anchors.fill: parent
                    anchors.margins: 10

                    property color accentRef: root.curveAccent
                    property bool isLightRef: root.lightSurface
                    onAccentRefChanged: requestPaint()
                    onIsLightRefChanged: requestPaint()

                    Connections {
                        target: eqController
                        function onStateChanged() { curveCanvas.requestPaint() }
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()

                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        var w = width
                        var h = height
                        if (w <= 4 || h <= 4) return

                        var midY = h * 0.5
                        var maxDb = 15.0
                        var isLt = root.lightSurface
                        var gridRgb = isLt ? "25, 26, 30" : "255, 255, 255"
                        var ac = Qt.color(root.curveAccent)
                        var acR = Math.round(ac.r * 255)
                        var acG = Math.round(ac.g * 255)
                        var acB = Math.round(ac.b * 255)

                        // Subtle horizontal dB grid (+12, +6, -6, -12)
                        var dbLines = [-12, -6, 6, 12]
                        for (var i = 0; i < dbLines.length; ++i) {
                            var y = midY - (dbLines[i] / maxDb) * (h * 0.44)
                            ctx.beginPath()
                            ctx.moveTo(0, y)
                            ctx.lineTo(w, y)
                            ctx.strokeStyle = "rgba(" + gridRgb + ", " + (isLt ? "0.07" : "0.05") + ")"
                            ctx.lineWidth = 1
                            ctx.stroke()
                        }

                        // Subtle vertical log-frequency grid (50, 100, 250, 500, 1k, 2k, 5k, 10k)
                        var freqs = [50, 100, 250, 500, 1000, 2000, 5000, 10000]
                        var minLog = Math.log(20) / Math.LN10
                        var maxLog = Math.log(20000) / Math.LN10
                        for (var j = 0; j < freqs.length; ++j) {
                            var fx = ((Math.log(freqs[j]) / Math.LN10 - minLog) / (maxLog - minLog)) * w
                            ctx.beginPath()
                            ctx.moveTo(fx, 0)
                            ctx.lineTo(fx, h)
                            ctx.strokeStyle = "rgba(" + gridRgb + ", " + (isLt ? "0.06" : "0.045") + ")"
                            ctx.lineWidth = 1
                            ctx.stroke()
                        }

                        // Luminous 0 dB center axis (soft outer halo + crisp hairline core)
                        ctx.beginPath()
                        ctx.moveTo(0, midY)
                        ctx.lineTo(w, midY)
                        ctx.strokeStyle = eqController.enabled
                                          ? ("rgba(" + acR + "," + acG + "," + acB + ", " + (isLt ? "0.14" : "0.16") + ")")
                                          : ("rgba(" + gridRgb + ", 0.08)")
                        ctx.lineWidth = 4
                        ctx.stroke()

                        ctx.beginPath()
                        ctx.moveTo(0, midY)
                        ctx.lineTo(w, midY)
                        ctx.strokeStyle = eqController.enabled
                                          ? ("rgba(" + acR + "," + acG + "," + acB + ", " + (isLt ? "0.38" : "0.42") + ")")
                                          : ("rgba(" + gridRgb + ", 0.22)")
                        ctx.lineWidth = 1
                        ctx.stroke()

                        var pts = eqController.curvePoints
                        if (!pts || pts.length < 2) return

                        // Smooth vertical feathered gradient fill under the EQ response curve
                        ctx.beginPath()
                        ctx.moveTo(0, h)
                        for (var k = 0; k < pts.length; ++k) {
                            var px = (k / (pts.length - 1)) * w
                            var py = midY - (Math.max(-maxDb, Math.min(maxDb, pts[k])) / maxDb) * (h * 0.44)
                            ctx.lineTo(px, py)
                        }
                        ctx.lineTo(w, h)
                        ctx.closePath()

                        var fillGrad = ctx.createLinearGradient(0, 4, 0, h)
                        if (eqController.enabled) {
                            fillGrad.addColorStop(0.00, "rgba(" + acR + "," + acG + "," + acB + ", " + (isLt ? "0.28" : "0.30") + ")")
                            fillGrad.addColorStop(0.55, "rgba(" + acR + "," + acG + "," + acB + ", " + (isLt ? "0.11" : "0.12") + ")")
                            fillGrad.addColorStop(1.00, "rgba(" + acR + "," + acG + "," + acB + ", 0.00)")
                        } else {
                            fillGrad.addColorStop(0.00, "rgba(" + gridRgb + ", 0.09)")
                            fillGrad.addColorStop(1.00, "rgba(" + gridRgb + ", 0.00)")
                        }
                        ctx.fillStyle = fillGrad
                        ctx.fill()

                        // Subtle glow under-stroke for response curve when active
                        if (eqController.enabled) {
                            ctx.beginPath()
                            for (var g = 0; g < pts.length; ++g) {
                                var gx = (g / (pts.length - 1)) * w
                                var gy = midY - (Math.max(-maxDb, Math.min(maxDb, pts[g])) / maxDb) * (h * 0.44)
                                if (g === 0) ctx.moveTo(gx, gy)
                                else ctx.lineTo(gx, gy)
                            }
                            ctx.strokeStyle = "rgba(" + acR + "," + acG + "," + acB + ", 0.24)"
                            ctx.lineWidth = 5
                            ctx.stroke()
                        }

                        // Crisp 2px response curve
                        ctx.beginPath()
                        for (var m = 0; m < pts.length; ++m) {
                            var cx = (m / (pts.length - 1)) * w
                            var cy = midY - (Math.max(-maxDb, Math.min(maxDb, pts[m])) / maxDb) * (h * 0.44)
                            if (m === 0) ctx.moveTo(cx, cy)
                            else ctx.lineTo(cx, cy)
                        }
                        ctx.strokeStyle = eqController.enabled
                                          ? ("rgba(" + acR + "," + acG + "," + acB + ", 0.96)")
                                          : ("rgba(" + gridRgb + ", 0.34)")
                        ctx.lineWidth = 2
                        ctx.stroke()

                        // PEQ Band Anchor Dots (plotted cleanly on log-frequency response canvas)
                        if (eqController.mode === "peq" && eqController.peqBands) {
                            var bands = eqController.peqBands
                            for (var b = 0; b < bands.length; ++b) {
                                var band = bands[b]
                                if (!band || band.freqHz <= 0) continue
                                var fClamped = Math.max(20, Math.min(20000, band.freqHz))
                                var bx = ((Math.log(fClamped) / Math.LN10 - minLog) / (maxLog - minLog)) * w
                                var by = midY - (Math.max(-maxDb, Math.min(maxDb, band.gainDb)) / maxDb) * (h * 0.44)
                                var isBandOn = Boolean(band.enabled) && eqController.enabled

                                // Outer halo
                                ctx.beginPath()
                                ctx.arc(bx, by, 7.5, 0, Math.PI * 2)
                                ctx.fillStyle = isBandOn
                                                ? ("rgba(" + acR + "," + acG + "," + acB + ", 0.22)")
                                                : ("rgba(" + gridRgb + ", 0.10)")
                                ctx.fill()

                                // Crisp dot body
                                ctx.beginPath()
                                ctx.arc(bx, by, 3.6, 0, Math.PI * 2)
                                ctx.fillStyle = isBandOn
                                                ? ("rgba(" + acR + "," + acG + "," + acB + ", 1.0)")
                                                : ("rgba(" + gridRgb + ", 0.40)")
                                ctx.fill()

                                // Inner core specular pinpoint
                                ctx.beginPath()
                                ctx.arc(bx, by, 1.4, 0, Math.PI * 2)
                                ctx.fillStyle = isLt ? "#FFFFFF" : "#141518"
                                ctx.fill()
                            }
                        }
                    }
                }

                // Minimalist corner axis hints
                Text {
                    anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 8
                    text: "+12 dB"
                    color: root.themeSpec ? root.themeSpec.textMuted : "#56565E"
                    font.family: Theme.fontFamily; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
                Text {
                    anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 8
                    text: "-12 dB"
                    color: root.themeSpec ? root.themeSpec.textMuted : "#56565E"
                    font.family: Theme.fontFamily; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
                Text {
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8
                    text: "20 Hz — 20 kHz"
                    color: root.themeSpec ? root.themeSpec.textMuted : "#56565E"
                    font.family: Theme.fontFamily; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
            }

            // Preamp anti-clipping bar + status message
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    text: "前级增益"
                    color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2"
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }

                Item {
                    id: preampTrack
                    Layout.preferredWidth: 160
                    height: 20

                    readonly property real ratio: (eqController.preampDb + 12.0) / 18.0

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 4
                        radius: 2
                        color: root.lightSurface ? "#1E191A1E" : "#26FFFFFF"

                        Rectangle {
                            width: Math.max(0, Math.min(parent.width, parent.width * preampTrack.ratio))
                            height: parent.height
                            radius: 2
                            color: root.curveAccent
                        }
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(0, Math.min(parent.width - width, parent.width * preampTrack.ratio - width / 2))
                        width: 12
                        height: 12
                        radius: 6
                        color: root.lightSurface ? root.themeSpec.accent : "#FFFFFF"
                        border.width: root.lightSurface ? 2 : 0
                        border.color: "#FFFFFF"
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(mouse) {
                            var r = Math.max(0, Math.min(1, mouse.x / width))
                            eqController.preampDb = Math.round((-12.0 + r * 18.0) * 10) / 10
                        }
                        onPositionChanged: function(mouse) {
                            if (pressed) {
                                var r = Math.max(0, Math.min(1, mouse.x / width))
                                eqController.preampDb = Math.round((-12.0 + r * 18.0) * 10) / 10
                            }
                        }
                        onDoubleClicked: eqController.preampDb = 0.0
                    }
                }

                Text {
                    Layout.preferredWidth: 54
                    text: (eqController.preampDb >= 0 ? "+" : "") + eqController.preampDb.toFixed(1) + " dB"
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#DCDCE2"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: eqController.statusMessage
                    color: root.themeSpec ? root.themeSpec.textMuted : "#7E828E"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                // AutoEQ paste import button (shown in PEQ mode)
                Rectangle {
                    visible: eqController.mode === "peq"
                    height: 26
                    width: autoEqTxt.implicitWidth + 20
                    radius: 7
                    color: autoEqMouse.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF"

                    Text {
                        id: autoEqTxt
                        anchors.centerIn: parent
                        text: "导入 AutoEQ"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8ED"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: autoEqMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: autoEqDialog.open()
                    }
                }

                // Add band button in PEQ mode
                Rectangle {
                    visible: eqController.mode === "peq"
                    height: 26
                    width: addBandTxt.implicitWidth + 18
                    radius: 7
                    color: addBandMouse.containsMouse ? root.controlHoverBg : root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF"

                    Text {
                        id: addBandTxt
                        anchors.centerIn: parent
                        text: "+ 频段"
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8ED"
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: addBandMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: eqController.addPeqBand()
                    }
                }
            }

            // =================================================================
            // MODE A: 10-BAND GRAPHIC EQ SLIDERS (double-click any slider = 0 dB)
            // =================================================================
            RowLayout {
                visible: eqController.mode === "geq"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6

                Repeater {
                    model: eqController.geqFrequencies

                    ColumnLayout {
                        id: bandCol
                        required property int index
                        required property var modelData
                        readonly property real gainVal: eqController.geqGains[index] !== undefined
                                                       ? eqController.geqGains[index] : 0.0

                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 6

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: (bandCol.gainVal >= 0 ? "+" : "") + bandCol.gainVal.toFixed(1)
                            color: Math.abs(bandCol.gainVal) > 0.05
                                   ? (root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2")
                                   : (root.themeSpec ? root.themeSpec.textMuted : "#686870")
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            font.features: ({ "tnum": 1 })
                        }

                        Item {
                            id: vSlider
                            Layout.fillHeight: true
                            Layout.preferredWidth: 28
                            Layout.alignment: Qt.AlignHCenter

                            readonly property real normY: 1.0 - (bandCol.gainVal + 12.0) / 24.0

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.topMargin: 8
                                anchors.bottomMargin: 8
                                width: 4
                                radius: 2
                                color: root.lightSurface ? "#1A191A1E" : "#22FFFFFF"

                                // 0 dB center notch
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 10
                                    height: 1
                                    color: root.lightSurface ? "#30191A1E" : "#2CFFFFFF"
                                }

                                // Gain fill bar from 0 dB center
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: parent.width
                                    radius: 2
                                    color: eqController.enabled
                                           ? root.curveAccent
                                           : (root.themeSpec ? root.themeSpec.textMuted : "#6A6A72")
                                    y: Math.min(parent.height * 0.5, parent.height * vSlider.normY)
                                    height: Math.abs(parent.height * vSlider.normY - parent.height * 0.5)
                                }
                            }

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 8 + (parent.height - 16) * vSlider.normY - height / 2
                                width: 14
                                height: 14
                                radius: 7
                                color: root.lightSurface
                                       ? (sliderMouse.containsMouse || sliderMouse.pressed ? root.themeSpec.accent : "#FFFFFF")
                                       : (sliderMouse.containsMouse || sliderMouse.pressed ? "#FFFFFF" : "#E6E6EC")
                                border.width: 2
                                border.color: root.lightSurface ? root.themeSpec.accent : root.panelBg
                            }

                            MouseArea {
                                id: sliderMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor

                                function updateFromY(my) {
                                    var usable = Math.max(1, height - 16)
                                    var ratio = 1.0 - Math.max(0, Math.min(1, (my - 8) / usable))
                                    var db = Math.round((-12.0 + ratio * 24.0) * 2) / 2
                                    eqController.setGeqBandGain(bandCol.index, db)
                                }

                                onPressed: function(mouse) { updateFromY(mouse.y) }
                                onPositionChanged: function(mouse) { if (pressed) updateFromY(mouse.y) }
                                onDoubleClicked: eqController.setGeqBandGain(bandCol.index, 0.0)
                            }
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: bandCol.modelData
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }

            // =================================================================
            // MODE B: PARAMETRIC EQ BAND EDITOR
            // =================================================================
            ListView {
                visible: eqController.mode === "peq"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 6
                model: eqController.peqBands

                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: peqRow
                    required property int index
                    required property var modelData

                    width: ListView.view.width - 6
                    height: 40
                    radius: 8
                    color: root.controlBg
                    border.width: 1
                    border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#14FFFFFF"

                    readonly property var typeLabels: ["PK", "LS", "HS", "LP", "HP"]

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        // Enable dot toggle
                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            color: peqRow.modelData.enabled
                                   ? root.curveAccent
                                   : (root.lightSurface ? "#CBC6BC" : "#2E3038")
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setPeqBand(
                                    peqRow.index, !peqRow.modelData.enabled, peqRow.modelData.type,
                                    peqRow.modelData.freqHz, peqRow.modelData.gainDb, peqRow.modelData.q
                                )
                            }
                        }

                        // Filter type cycle button
                        Rectangle {
                            width: 38
                            height: 24
                            radius: 6
                            color: root.controlHoverBg
                            Text {
                                anchors.centerIn: parent
                                text: peqRow.typeLabels[peqRow.modelData.type]
                                color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setPeqBand(
                                    peqRow.index, peqRow.modelData.enabled, (peqRow.modelData.type + 1) % 5,
                                    peqRow.modelData.freqHz, peqRow.modelData.gainDb, peqRow.modelData.q
                                )
                            }
                        }

                        // Frequency Hz input
                        Text { text: "Hz"; color: root.themeSpec ? root.themeSpec.textMuted : "#7A7A82"; font.pixelSize: 10 }
                        Rectangle {
                            width: 64; height: 24; radius: 6
                            color: root.cardInsetBg
                            border.width: 1
                            border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1FFFFFFF"
                            TextInput {
                                anchors.fill: parent; anchors.margins: 4
                                verticalAlignment: TextInput.AlignVCenter
                                horizontalAlignment: TextInput.AlignRight
                                color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                font.family: Theme.fontFamily; font.pixelSize: 11; font.features: ({ "tnum": 1 })
                                text: Math.round(peqRow.modelData.freqHz).toString()
                                selectByMouse: true
                                onEditingFinished: {
                                    var f = parseFloat(text)
                                    if (!isNaN(f)) {
                                        eqController.setPeqBand(peqRow.index, peqRow.modelData.enabled, peqRow.modelData.type,
                                                                f, peqRow.modelData.gainDb, peqRow.modelData.q)
                                    }
                                }
                            }
                        }

                        // Gain dB slider + readout
                        Text { text: "dB"; color: root.themeSpec ? root.themeSpec.textMuted : "#7A7A82"; font.pixelSize: 10 }
                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: (peqRow.modelData.gainDb + 15.0) / 30.0

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 3; radius: 1.5
                                color: root.lightSurface ? "#1E191A1E" : "#26FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 1.5
                                    color: eqController.enabled
                                           ? root.curveAccent
                                           : (root.themeSpec ? root.themeSpec.textMuted : "#707078")
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                function applyX(mx) {
                                    var r = Math.max(0, Math.min(1, mx / width))
                                    var g = Math.round((-15.0 + r * 30.0) * 10) / 10
                                    eqController.setPeqBand(peqRow.index, peqRow.modelData.enabled, peqRow.modelData.type,
                                                            peqRow.modelData.freqHz, g, peqRow.modelData.q)
                                }
                                onPressed: function(mouse) { applyX(mouse.x) }
                                onPositionChanged: function(mouse) { if (pressed) applyX(mouse.x) }
                                onDoubleClicked: eqController.setPeqBand(peqRow.index, peqRow.modelData.enabled, peqRow.modelData.type,
                                                                         peqRow.modelData.freqHz, 0.0, peqRow.modelData.q)
                            }
                        }
                        Text {
                            Layout.preferredWidth: 42
                            horizontalAlignment: Text.AlignRight
                            text: (peqRow.modelData.gainDb >= 0 ? "+" : "") + peqRow.modelData.gainDb.toFixed(1)
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8ED"
                            font.family: Theme.fontFamily; font.pixelSize: 11; font.features: ({ "tnum": 1 })
                        }

                        // Q factor input
                        Text { text: "Q"; color: root.themeSpec ? root.themeSpec.textMuted : "#7A7A82"; font.pixelSize: 10 }
                        Rectangle {
                            width: 46; height: 24; radius: 6
                            color: root.cardInsetBg
                            border.width: 1
                            border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1FFFFFFF"
                            TextInput {
                                anchors.fill: parent; anchors.margins: 4
                                verticalAlignment: TextInput.AlignVCenter
                                horizontalAlignment: TextInput.AlignRight
                                color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                                font.family: Theme.fontFamily; font.pixelSize: 11; font.features: ({ "tnum": 1 })
                                text: peqRow.modelData.q.toFixed(2)
                                selectByMouse: true
                                onEditingFinished: {
                                    var qv = parseFloat(text)
                                    if (!isNaN(qv)) {
                                        eqController.setPeqBand(peqRow.index, peqRow.modelData.enabled, peqRow.modelData.type,
                                                                peqRow.modelData.freqHz, peqRow.modelData.gainDb, qv)
                                    }
                                }
                            }
                        }

                        // Delete band button
                        Item {
                            width: 22; height: 22
                            SvgIcon {
                                anchors.centerIn: parent
                                name: "win-close"
                                size: 11
                                color: root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.removePeqBand(peqRow.index)
                            }
                        }
                    }
                }
            }
        }
    }

    // Save custom preset popup
    Popup {
        id: savePresetPopup
        anchors.centerIn: parent
        width: 306
        height: 128
        modal: true
        padding: 16
        background: Rectangle {
            radius: 12
            color: root.themeSpec ? root.themeSpec.surfaceRaised : "#F722242A"
            border.width: 1
            border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#28FFFFFF"
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            Text {
                text: "保存当前 EQ 为预设（如耳机或音箱名）"
                color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
            }

            Rectangle {
                Layout.fillWidth: true; height: 32; radius: 8
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#26FFFFFF"
                TextInput {
                    id: saveNameInput
                    anchors.fill: parent; anchors.margins: 8
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF"
                    font.family: Theme.fontFamily; font.pixelSize: 12; selectByMouse: true
                    onAccepted: {
                        eqController.saveCustomPreset(text)
                        savePresetPopup.close()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Rectangle {
                    visible: !eqController.activePresetBuiltIn
                    width: 58; height: 28; radius: 7; color: "#36D93848"
                    Text { anchors.centerIn: parent; text: "删除"; color: "#D93848"; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: { eqController.deleteCustomPreset(eqController.activePreset); savePresetPopup.close() }
                    }
                }
                Rectangle {
                    width: 64; height: 28; radius: 7
                    color: root.lightSurface ? "#191A1E" : "#EBEBF0"
                    Text {
                        anchors.centerIn: parent
                        text: "保存"
                        color: root.lightSurface ? "#FFFFFF" : "#141416"
                        font.family: Theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: { eqController.saveCustomPreset(saveNameInput.text); savePresetPopup.close() }
                    }
                }
            }
        }
    }

    // AutoEQ / EqualizerAPO text paste import dialog
    Popup {
        id: autoEqDialog
        anchors.centerIn: parent
        width: Math.min(root.width - 48, 460)
        height: 300
        modal: true
        padding: 16
        background: Rectangle {
            radius: 12
            color: root.themeSpec ? root.themeSpec.surfaceRaised : "#F722242A"
            border.width: 1
            border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#28FFFFFF"
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Text {
                text: "粘贴 AutoEQ / EqualizerAPO ParametricEQ 文本"
                color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold
            }

            Rectangle {
                Layout.fillWidth: true; height: 30; radius: 7
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#20FFFFFF"
                TextInput {
                    id: autoEqNameInput
                    anchors.fill: parent; anchors.margins: 7
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF"
                    font.family: Theme.fontFamily; font.pixelSize: 12; selectByMouse: true
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "预设名（可选，如 HD600 / 桌面音箱）"
                        color: root.themeSpec ? root.themeSpec.textMuted : "#5E5E66"
                        font.family: Theme.fontFamily; font.pixelSize: 11; visible: parent.text === ""
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 8
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#20FFFFFF"
                ScrollView {
                    anchors.fill: parent; anchors.margins: 6
                    TextArea {
                        id: autoEqTextArea
                        color: root.themeSpec ? root.themeSpec.textPrimary : "#DCE0E8"
                        font.pixelSize: 11; font.family: "Consolas"
                        placeholderText: "Preamp: -4.2 dB\nFilter 1: ON PK Fc 105 Hz Gain -2.3 dB Q 0.71"
                        placeholderTextColor: root.themeSpec ? root.themeSpec.textMuted : "#50525A"
                        background: null
                        wrapMode: TextArea.Wrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Rectangle {
                    width: 64; height: 28; radius: 7
                    color: root.controlBg
                    Text {
                        anchors.centerIn: parent
                        text: "取消"
                        color: root.themeSpec ? root.themeSpec.textSecondary : "#C8C8CE"
                        font.family: Theme.fontFamily; font.pixelSize: 11
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: autoEqDialog.close() }
                }
                Rectangle {
                    width: 72; height: 28; radius: 7
                    color: root.lightSurface ? "#191A1E" : "#EBEBF0"
                    Text {
                        anchors.centerIn: parent
                        text: "导入应用"
                        color: root.lightSurface ? "#FFFFFF" : "#141416"
                        font.family: Theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (eqController.importAutoEqText(autoEqTextArea.text, autoEqNameInput.text)) {
                                autoEqDialog.close()
                            }
                        }
                    }
                }
            }
        }
    }
}
