import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property bool opened: false
    signal closeRequested()

    visible: opacity > 0.01
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

    readonly property bool narrowMode: width < 680

    // Dim backdrop (click outside to dismiss)
    Rectangle {
        anchors.fill: parent
        color: "#A80B0C10"

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    // Main EQ Console Surface
    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 760)
        height: Math.min(parent.height - 44, 560)
        radius: 14
        color: "#F51B1C20"
        border.width: 1
        border.color: "#22FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        // Swallow backdrop clicks inside panel
        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            // Header: Title + Power Switch + GEQ/PEQ Mode + Presets + Close
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Bypass / Enable toggle pill
                Rectangle {
                    width: 44
                    height: 24
                    radius: 12
                    color: eqController.enabled ? appController.playingAccentColor : "#2C2E34"
                    Behavior on color { ColorAnimation { duration: 160 } }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        y: 3
                        x: eqController.enabled ? 23 : 3
                        color: "#FFFFFF"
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
                    color: "#F2F2F7"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                // Channel A / B selector (shown when dual output is enabled or editing channel B)
                Rectangle {
                    visible: audioOutputController.dualOutputEnabled || eqController.editingChannel === 1
                    width: 108
                    height: 28
                    radius: 8
                    color: "#16FFFFFF"
                    border.width: 1
                    border.color: "#1AFFFFFF"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.editingChannel === 0 ? "#2EFFFFFF" : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "通道 A"
                                color: eqController.editingChannel === 0 ? "#FFFFFF" : "#9A9AA2"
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
                            color: eqController.editingChannel === 1 ? "#2EFFFFFF" : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "通道 B"
                                color: eqController.editingChannel === 1 ? "#8CC4FF" : "#9A9AA2"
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
                    color: "#16FFFFFF"
                    border.width: 1
                    border.color: "#1AFFFFFF"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: eqController.mode === "geq" ? "#2EFFFFFF" : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "10 段"
                                color: eqController.mode === "geq" ? "#FFFFFF" : "#9A9AA2"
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
                            color: eqController.mode === "peq" ? "#2EFFFFFF" : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "PEQ"
                                color: eqController.mode === "peq" ? "#FFFFFF" : "#9A9AA2"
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

                // Preset selector
                StyledComboBox {
                    id: presetCombo
                    Layout.preferredWidth: root.narrowMode ? 120 : 164
                    height: 28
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
                    color: saveMouse.containsMouse ? "#22FFFFFF" : "#12FFFFFF"
                    SvgIcon { anchors.centerIn: parent; name: "folder-plus"; size: 14; color: "#DCDCE2" }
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
                    color: resetMouse.containsMouse ? "#22FFFFFF" : "#12FFFFFF"
                    SvgIcon { anchors.centerIn: parent; name: "refresh"; size: 14; color: "#DCDCE2" }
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
                    color: closeMouse.containsMouse ? "#22FFFFFF" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 13; color: "#C8C8CE" }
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
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 138
                radius: 10
                color: "#141518"
                border.width: 1
                border.color: "#16FFFFFF"
                clip: true

                Canvas {
                    id: curveCanvas
                    anchors.fill: parent
                    anchors.margins: 10

                    Connections {
                        target: eqController
                        function onStateChanged() { curveCanvas.requestPaint() }
                    }
                    Connections {
                        target: appController
                        function onPlayingThemeChanged() { curveCanvas.requestPaint() }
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

                        // Subtle horizontal dB grid (+12, +6, 0, -6, -12)
                        var dbLines = [-12, -6, 0, 6, 12]
                        for (var i = 0; i < dbLines.length; ++i) {
                            var y = midY - (dbLines[i] / maxDb) * (h * 0.44)
                            ctx.beginPath()
                            ctx.moveTo(0, y)
                            ctx.lineTo(w, y)
                            ctx.strokeStyle = dbLines[i] === 0 ? "rgba(255,255,255,0.16)" : "rgba(255,255,255,0.05)"
                            ctx.lineWidth = 1
                            ctx.stroke()
                        }

                        // Subtle vertical log-frequency grid (50, 100, 500, 1k, 5k, 10k)
                        var freqs = [50, 100, 250, 500, 1000, 2000, 5000, 10000]
                        var minLog = Math.log(20) / Math.LN10
                        var maxLog = Math.log(20000) / Math.LN10
                        for (var j = 0; j < freqs.length; ++j) {
                            var fx = ((Math.log(freqs[j]) / Math.LN10 - minLog) / (maxLog - minLog)) * w
                            ctx.beginPath()
                            ctx.moveTo(fx, 0)
                            ctx.lineTo(fx, h)
                            ctx.strokeStyle = "rgba(255,255,255,0.045)"
                            ctx.lineWidth = 1
                            ctx.stroke()
                        }

                        var pts = eqController.curvePoints
                        if (!pts || pts.length < 2) return

                        // Filled area under curve relative to 0 dB
                        ctx.beginPath()
                        ctx.moveTo(0, midY)
                        for (var k = 0; k < pts.length; ++k) {
                            var px = (k / (pts.length - 1)) * w
                            var py = midY - (Math.max(-maxDb, Math.min(maxDb, pts[k])) / maxDb) * (h * 0.44)
                            ctx.lineTo(px, py)
                        }
                        ctx.lineTo(w, midY)
                        ctx.closePath()
                        ctx.fillStyle = eqController.enabled ? "rgba(110, 168, 240, 0.14)" : "rgba(255, 255, 255, 0.05)"
                        ctx.fill()

                        // Crisp 2px response curve
                        ctx.beginPath()
                        for (var m = 0; m < pts.length; ++m) {
                            var cx = (m / (pts.length - 1)) * w
                            var cy = midY - (Math.max(-maxDb, Math.min(maxDb, pts[m])) / maxDb) * (h * 0.44)
                            if (m === 0) ctx.moveTo(cx, cy)
                            else ctx.lineTo(cx, cy)
                        }
                        ctx.strokeStyle = eqController.enabled ? appController.playingAccentColor : "rgba(255,255,255,0.34)"
                        ctx.lineWidth = 2
                        ctx.stroke()
                    }
                }

                // Minimalist corner axis hints
                Text {
                    anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 8
                    text: "+12 dB"; color: "#56565E"; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
                Text {
                    anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 8
                    text: "-12 dB"; color: "#56565E"; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
                Text {
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8
                    text: "20 Hz — 20 kHz"; color: "#56565E"; font.pixelSize: 10; font.features: ({ "tnum": 1 })
                }
            }

            // Preamp anti-clipping bar + status message
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    text: "前级增益"
                    color: "#9A9AA2"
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
                        color: "#26FFFFFF"

                        Rectangle {
                            width: Math.max(0, Math.min(parent.width, parent.width * preampTrack.ratio))
                            height: parent.height
                            radius: 2
                            color: "#D8D8E0"
                        }
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(0, Math.min(parent.width - width, parent.width * preampTrack.ratio - width / 2))
                        width: 12
                        height: 12
                        radius: 6
                        color: "#FFFFFF"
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
                    color: "#DCDCE2"
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: eqController.statusMessage
                    color: "#7E828E"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                // AutoEQ paste import button (shown in PEQ mode)
                Rectangle {
                    visible: eqController.mode === "peq"
                    height: 26
                    width: autoEqTxt.implicitWidth + 20
                    radius: 7
                    color: autoEqMouse.containsMouse ? "#28FFFFFF" : "#16FFFFFF"
                    border.width: 1
                    border.color: "#1EFFFFFF"

                    Text {
                        id: autoEqTxt
                        anchors.centerIn: parent
                        text: "导入 AutoEQ"
                        color: "#E8E8ED"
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
                    color: addBandMouse.containsMouse ? "#28FFFFFF" : "#16FFFFFF"
                    border.width: 1
                    border.color: "#1EFFFFFF"

                    Text {
                        id: addBandTxt
                        anchors.centerIn: parent
                        text: "+ 频段"
                        color: "#E8E8ED"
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
                            color: Math.abs(bandCol.gainVal) > 0.05 ? "#ECECF2" : "#686870"
                            font.pixelSize: 10
                            font.features: ({ "tnum": 1 })
                        }

                        // Vertical precision fader
                        Item {
                            id: vSlider
                            Layout.fillHeight: true
                            Layout.preferredWidth: 28
                            Layout.alignment: Qt.AlignHCenter

                            readonly property real normY: 1.0 - (bandCol.gainVal + 12.0) / 24.0

                            // Track line
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.topMargin: 8
                                anchors.bottomMargin: 8
                                width: 4
                                radius: 2
                                color: "#22FFFFFF"

                                // 0 dB center notch
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 10
                                    height: 1
                                    color: "#2CFFFFFF"
                                }

                                // Gain fill bar from 0 dB center
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: parent.width
                                    radius: 2
                                    color: eqController.enabled ? appController.playingAccentColor : "#6A6A72"
                                    y: Math.min(parent.height * 0.5, parent.height * vSlider.normY)
                                    height: Math.abs(parent.height * vSlider.normY - parent.height * 0.5)
                                }
                            }

                            // Thumb knob
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 8 + (parent.height - 16) * vSlider.normY - height / 2
                                width: 14
                                height: 14
                                radius: 7
                                color: sliderMouse.containsMouse || sliderMouse.pressed ? "#FFFFFF" : "#E6E6EC"
                                border.width: 2
                                border.color: "#1B1C20"
                            }

                            MouseArea {
                                id: sliderMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor

                                function updateFromY(my) {
                                    var usable = Math.max(1, height - 16)
                                    var ratio = 1.0 - Math.max(0, Math.min(1, (my - 8) / usable))
                                    var db = Math.round((-12.0 + ratio * 24.0) * 2) / 2 // 0.5 dB steps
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
                            color: "#8E8E93"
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
                    color: "#16FFFFFF"
                    border.width: 1
                    border.color: "#14FFFFFF"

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
                            color: peqRow.modelData.enabled ? appController.playingAccentColor : "#2E3038"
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
                            color: "#22FFFFFF"
                            Text {
                                anchors.centerIn: parent
                                text: peqRow.typeLabels[peqRow.modelData.type]
                                color: "#F2F2F7"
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
                        Text { text: "Hz"; color: "#7A7A82"; font.pixelSize: 10 }
                        Rectangle {
                            width: 64; height: 24; radius: 6; color: "#141518"; border.width: 1; border.color: "#1FFFFFFF"
                            TextInput {
                                anchors.fill: parent; anchors.margins: 4
                                verticalAlignment: TextInput.AlignVCenter
                                horizontalAlignment: TextInput.AlignRight
                                color: "#F2F2F7"; font.pixelSize: 11; font.features: ({ "tnum": 1 })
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
                        Text { text: "dB"; color: "#7A7A82"; font.pixelSize: 10 }
                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: (peqRow.modelData.gainDb + 15.0) / 30.0

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 3; radius: 1.5; color: "#26FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 1.5
                                    color: eqController.enabled ? appController.playingAccentColor : "#707078"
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
                            color: "#E8E8ED"; font.pixelSize: 11; font.features: ({ "tnum": 1 })
                        }

                        // Q factor input
                        Text { text: "Q"; color: "#7A7A82"; font.pixelSize: 10 }
                        Rectangle {
                            width: 46; height: 24; radius: 6; color: "#141518"; border.width: 1; border.color: "#1FFFFFFF"
                            TextInput {
                                anchors.fill: parent; anchors.margins: 4
                                verticalAlignment: TextInput.AlignVCenter
                                horizontalAlignment: TextInput.AlignRight
                                color: "#F2F2F7"; font.pixelSize: 11; font.features: ({ "tnum": 1 })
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
                            SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 11; color: "#8E8E93" }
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
        width: 300
        height: 126
        modal: true
        padding: 16
        background: Rectangle {
            radius: 12; color: "#F722242A"; border.width: 1; border.color: "#28FFFFFF"
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            Text { text: "保存当前 EQ 为预设（如耳机或音箱名）"; color: "#ECECF2"; font.pixelSize: 12; font.weight: Font.Medium }

            Rectangle {
                Layout.fillWidth: true; height: 32; radius: 8; color: "#141518"; border.width: 1; border.color: "#26FFFFFF"
                TextInput {
                    id: saveNameInput
                    anchors.fill: parent; anchors.margins: 8
                    verticalAlignment: TextInput.AlignVCenter
                    color: "#FFFFFF"; font.pixelSize: 12; selectByMouse: true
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
                    Text { anchors.centerIn: parent; text: "删除"; color: "#FF8590"; font.pixelSize: 11 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: { eqController.deleteCustomPreset(eqController.activePreset); savePresetPopup.close() }
                    }
                }
                Rectangle {
                    width: 64; height: 28; radius: 7; color: "#EBEBF0"
                    Text { anchors.centerIn: parent; text: "保存"; color: "#141416"; font.pixelSize: 11; font.weight: Font.DemiBold }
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
            radius: 12; color: "#F722242A"; border.width: 1; border.color: "#28FFFFFF"
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Text {
                text: "粘贴 AutoEQ / EqualizerAPO ParametricEQ 文本"
                color: "#ECECF2"; font.pixelSize: 13; font.weight: Font.DemiBold
            }

            Rectangle {
                Layout.fillWidth: true; height: 30; radius: 7; color: "#141518"; border.width: 1; border.color: "#20FFFFFF"
                TextInput {
                    id: autoEqNameInput
                    anchors.fill: parent; anchors.margins: 7
                    verticalAlignment: TextInput.AlignVCenter
                    color: "#FFFFFF"; font.pixelSize: 12; selectByMouse: true
                    Text {
                        anchors.fill: parent; verticalAlignment: Text.AlignVCenter
                        text: "预设名（可选，如 HD600 / 桌面音箱）"
                        color: "#5E5E66"; font.pixelSize: 11; visible: parent.text === ""
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 8; color: "#141518"; border.width: 1; border.color: "#20FFFFFF"
                ScrollView {
                    anchors.fill: parent; anchors.margins: 6
                    TextArea {
                        id: autoEqTextArea
                        color: "#DCE0E8"; font.pixelSize: 11; font.family: "Consolas"
                        placeholderText: "Preamp: -4.2 dB\nFilter 1: ON PK Fc 105 Hz Gain -2.3 dB Q 0.71"
                        placeholderTextColor: "#50525A"
                        background: null
                        wrapMode: TextArea.Wrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Rectangle {
                    width: 64; height: 28; radius: 7; color: "#18FFFFFF"
                    Text { anchors.centerIn: parent; text: "取消"; color: "#C8C8CE"; font.pixelSize: 11 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: autoEqDialog.close() }
                }
                Rectangle {
                    width: 72; height: 28; radius: 7; color: "#EBEBF0"
                    Text { anchors.centerIn: parent; text: "导入应用"; color: "#141416"; font.pixelSize: 11; font.weight: Font.DemiBold }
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
