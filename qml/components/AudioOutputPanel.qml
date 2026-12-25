import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property bool opened: false
    signal closeRequested()
    signal openEqForChannel(int channel)

    visible: opacity > 0.01
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

    onOpenedChanged: {
        if (opened) {
            audioOutputController.refreshDevices()
        }
    }

    // Dim backdrop
    Rectangle {
        anchors.fill: parent
        color: "#A80B0C10"
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 600)
        height: Math.min(parent.height - 48, contentCol.implicitHeight + 40)
        radius: 14
        color: "#F51B1C20"
        border.width: 1
        border.color: "#22FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: contentCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            spacing: 16

            // Header: Title + Active Mode Badge + Refresh Devices + Close
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon {
                    name: audioOutputController.dualOutputActive ? "dual-output" : "output-device"
                    size: 18
                    color: "#F2F2F7"
                }

                Text {
                    text: "音频输出路由"
                    color: "#F2F2F7"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                // Active engine mode badge
                Rectangle {
                    height: 22
                    width: badgeTxt.implicitWidth + 14
                    radius: 6
                    color: audioOutputController.exclusiveActive
                           ? "#2AE8C372"
                           : (audioOutputController.dualOutputActive ? "#2A7AB8F5" : "#16FFFFFF")
                    border.width: 1
                    border.color: audioOutputController.exclusiveActive
                                  ? "#55E8C372"
                                  : (audioOutputController.dualOutputActive ? "#557AB8F5" : "#1CFFFFFF")

                    Text {
                        id: badgeTxt
                        anchors.centerIn: parent
                        text: audioOutputController.modeBadge
                        color: audioOutputController.exclusiveActive
                               ? "#F4D38B"
                               : (audioOutputController.dualOutputActive ? "#A6D4FF" : "#A6A6AE")
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }
                }

                Item { Layout.fillWidth: true }

                // Refresh WASAPI endpoints (hot-plug USB DAC / headphones)
                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: refM.containsMouse ? "#22FFFFFF" : "#12FFFFFF"
                    SvgIcon { anchors.centerIn: parent; name: "refresh"; size: 14; color: "#DCDCE2" }
                    MouseArea {
                        id: refM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: audioOutputController.refreshDevices()
                    }
                }

                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: clsM.containsMouse ? "#22FFFFFF" : "transparent"
                    SvgIcon { anchors.centerIn: parent; name: "win-close"; size: 13; color: "#C8C8CE" }
                    MouseArea {
                        id: clsM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }
            }

            // Route Mode Switcher: Single Route (supports Exclusive) vs Dual Simultaneous (2 Headphones)
            Rectangle {
                Layout.fillWidth: true
                height: 36
                radius: 9
                color: "#14FFFFFF"
                border.width: 1
                border.color: "#1AFFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 3
                    spacing: 3

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: !audioOutputController.dualOutputEnabled ? "#2AFFFFFF" : "transparent"

                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            SvgIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "output-device"
                                size: 13
                                color: !audioOutputController.dualOutputEnabled ? "#FFFFFF" : "#8E8E93"
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "单路输出（音箱 / 耳机）"
                                color: !audioOutputController.dualOutputEnabled ? "#FFFFFF" : "#9A9AA2"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: audioOutputController.dualOutputEnabled = false
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: audioOutputController.dualOutputEnabled ? "#2AFFFFFF" : "transparent"

                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            SvgIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "dual-output"
                                size: 13
                                color: audioOutputController.dualOutputEnabled ? "#FFFFFF" : "#8E8E93"
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "双人同时输出（独立 EQ）"
                                color: audioOutputController.dualOutputEnabled ? "#FFFFFF" : "#9A9AA2"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: audioOutputController.dualOutputEnabled = true
                        }
                    }
                }
            }

            // =================================================================
            // CHANNEL A: PRIMARY OUTPUT
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: chACol.implicitHeight + 24
                radius: 10
                color: "#141518"
                border.width: 1
                border.color: "#16FFFFFF"

                ColumnLayout {
                    id: chACol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            text: audioOutputController.dualOutputEnabled ? "通道 A · 主输出" : "主输出设备"
                            color: "#ECECF2"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Item { Layout.fillWidth: true }

                        // WASAPI Exclusive toggle (available in single-route mode)
                        RowLayout {
                            visible: !audioOutputController.dualOutputEnabled
                            spacing: 8

                            Text {
                                text: "WASAPI 独占"
                                color: audioOutputController.exclusiveActive ? "#F4D38B" : "#8E8E93"
                                font.pixelSize: 11
                            }

                            Rectangle {
                                width: 38; height: 20; radius: 10
                                color: audioOutputController.exclusiveRequested ? "#D9B45C" : "#2C2E34"
                                Behavior on color { ColorAnimation { duration: 150 } }

                                Rectangle {
                                    width: 14; height: 14; radius: 7; y: 3
                                    x: audioOutputController.exclusiveRequested ? 21 : 3
                                    color: "#FFFFFF"
                                    Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: audioOutputController.exclusiveRequested = !audioOutputController.exclusiveRequested
                                }
                            }
                        }
                    }

                    // Device selector A
                    StyledComboBox {
                        Layout.fillWidth: true
                        height: 32
                        model: audioOutputController.deviceNames
                        currentIndex: audioOutputController.primaryDeviceIndex
                        onActivated: function(idx) {
                            audioOutputController.selectPrimaryDeviceByIndex(idx)
                        }
                    }

                    // Independent EQ Preset Selector for Channel A
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            width: 14; height: 14; radius: 7
                            color: eqController.primaryEnabled ? appController.playingAccentColor : "#2E3038"
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setChannelEnabled(0, !eqController.primaryEnabled)
                            }
                        }

                        Text {
                            text: "EQ 预设"
                            color: "#9A9AA2"
                            font.pixelSize: 11
                        }

                        StyledComboBox {
                            Layout.fillWidth: true
                            height: 28
                            model: eqController.presetNames
                            displayText: eqController.primaryEnabled
                                         ? eqController.primaryPresetName
                                         : (eqController.primaryPresetName + "（已旁通）")
                            onActivated: function(idx) {
                                eqController.applyPresetToChannel(0, eqController.presetNames[idx])
                            }
                        }

                        Rectangle {
                            height: 28
                            width: tuneATxt.implicitWidth + 18
                            radius: 7
                            color: tuneAM.containsMouse ? "#28FFFFFF" : "#16FFFFFF"
                            border.width: 1; border.color: "#1EFFFFFF"

                            Text {
                                id: tuneATxt
                                anchors.centerIn: parent
                                text: "调音"
                                color: "#E8E8ED"
                                font.pixelSize: 11
                            }

                            MouseArea {
                                id: tuneAM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.openEqForChannel(0)
                            }
                        }
                    }
                }
            }

            // =================================================================
            // CHANNEL B: SECONDARY OUTPUT (Independent Headphones + Independent EQ B)
            // =================================================================
            Rectangle {
                visible: audioOutputController.dualOutputEnabled
                Layout.fillWidth: true
                implicitHeight: chBCol.implicitHeight + 24
                radius: 10
                color: "#141518"
                border.width: 1
                border.color: audioOutputController.dualOutputActive ? "#387AB8F5" : "#16FFFFFF"

                ColumnLayout {
                    id: chBCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            text: "通道 B · 副输出（第二副耳机）"
                            color: "#ECECF2"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: audioOutputController.dualOutputActive ? "同步输出中" : "待选择独立设备"
                            color: audioOutputController.dualOutputActive ? "#8CC4FF" : "#8E8E93"
                            font.pixelSize: 11
                        }
                    }

                    // Device selector B
                    StyledComboBox {
                        Layout.fillWidth: true
                        height: 32
                        model: audioOutputController.deviceNames
                        currentIndex: audioOutputController.secondaryDeviceIndex
                        onActivated: function(idx) {
                            audioOutputController.selectSecondaryDeviceByIndex(idx)
                        }
                    }

                    // Independent Volume for Channel B
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Item {
                            width: 22; height: 22
                            SvgIcon {
                                anchors.centerIn: parent
                                name: (audioOutputController.secondaryMuted || audioOutputController.secondaryVolume <= 0.01)
                                      ? "volume-mute"
                                      : (audioOutputController.secondaryVolume < 0.5 ? "volume-low" : "volume-high")
                                size: 15
                                color: "#C8C8CE"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: audioOutputController.toggleSecondaryMute()
                            }
                        }

                        Text { text: "独立音量"; color: "#9A9AA2"; font.pixelSize: 11 }

                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: audioOutputController.secondaryMuted ? 0 : audioOutputController.secondaryVolume

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 4; radius: 2; color: "#26FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 2
                                    color: "#8CC4FF"
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                function applyVol(mx) {
                                    if (audioOutputController.secondaryMuted) audioOutputController.secondaryMuted = false
                                    audioOutputController.secondaryVolume = Math.max(0, Math.min(1, mx / width))
                                }
                                onPressed: function(mouse) { applyVol(mouse.x) }
                                onPositionChanged: function(mouse) { if (pressed) applyVol(mouse.x) }
                            }
                        }

                        Text {
                            Layout.preferredWidth: 34
                            horizontalAlignment: Text.AlignRight
                            text: Math.round(audioOutputController.secondaryVolume * 100) + "%"
                            color: "#DCDCE2"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    // Independent EQ Preset Selector for Channel B
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            width: 14; height: 14; radius: 7
                            color: eqController.secondaryEnabled ? "#8CC4FF" : "#2E3038"
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setChannelEnabled(1, !eqController.secondaryEnabled)
                            }
                        }

                        Text { text: "独立 EQ"; color: "#9A9AA2"; font.pixelSize: 11 }

                        StyledComboBox {
                            Layout.fillWidth: true
                            height: 28
                            model: eqController.presetNames
                            displayText: eqController.secondaryEnabled
                                         ? eqController.secondaryPresetName
                                         : (eqController.secondaryPresetName + "（已旁通）")
                            onActivated: function(idx) {
                                eqController.applyPresetToChannel(1, eqController.presetNames[idx])
                            }
                        }

                        Rectangle {
                            height: 28
                            width: tuneBTxt.implicitWidth + 18
                            radius: 7
                            color: tuneBM.containsMouse ? "#28FFFFFF" : "#16FFFFFF"
                            border.width: 1; border.color: "#1EFFFFFF"

                            Text {
                                id: tuneBTxt
                                anchors.centerIn: parent
                                text: "调音"
                                color: "#E8E8ED"
                                font.pixelSize: 11
                            }

                            MouseArea {
                                id: tuneBM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.openEqForChannel(1)
                            }
                        }
                    }

                    // Sync Delay Compensation (0 .. 250 ms)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text { text: "延迟补偿"; color: "#9A9AA2"; font.pixelSize: 11 }

                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: audioOutputController.secondaryDelayMs / 250.0

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 3; radius: 1.5; color: "#22FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 1.5
                                    color: "#B4B4BE"
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                function applyDelay(mx) {
                                    var r = Math.max(0, Math.min(1, mx / width))
                                    audioOutputController.secondaryDelayMs = Math.round(r * 50) * 5 // 5ms steps
                                }
                                onPressed: function(mouse) { applyDelay(mouse.x) }
                                onPositionChanged: function(mouse) { if (pressed) applyDelay(mouse.x) }
                                onDoubleClicked: audioOutputController.secondaryDelayMs = 20
                            }
                        }

                        Text {
                            Layout.preferredWidth: 44
                            horizontalAlignment: Text.AlignRight
                            text: audioOutputController.secondaryDelayMs + " ms"
                            color: "#A6A6AE"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }

            // Subtle Status / Hardware Hint Footer
            Text {
                visible: audioOutputController.statusMessage !== ""
                Layout.fillWidth: true
                text: audioOutputController.statusMessage
                color: "#8E929E"
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
        }
    }
}
