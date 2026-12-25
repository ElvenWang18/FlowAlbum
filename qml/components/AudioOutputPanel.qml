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
    signal openEqForChannel(int channel)

    readonly property bool lightSurface: Boolean(themeSpec && themeSpec.isLight)
    readonly property color panelBg: themeSpec ? themeSpec.surfacePanel : "#F61B1D22"
    readonly property color cardInsetBg: lightSurface ? "#EFECE6" : "#121317"
    readonly property color controlBg: lightSurface ? "#0D191A1E" : "#14FFFFFF"
    readonly property color controlHoverBg: lightSurface ? "#18191A1E" : "#22FFFFFF"
    readonly property color controlActiveBg: lightSurface ? "#FFFFFF" : "#2CFFFFFF"
    readonly property color accentPrimary: themeSpec ? themeSpec.accent : "#EAEAF0"
    readonly property color accentSoft: themeSpec ? themeSpec.accentSoft : "#8CC4FF"

    visible: opacity > 0.01
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

    onOpenedChanged: {
        if (opened) {
            audioOutputController.refreshDevices()
        }
    }

    // Theme-aware dropdown selector (works identically on Dark & Light Gallery themes)
    component ThemeDropdown : Item {
        id: dd
        property var model: []
        property int currentIndex: -1
        property string displayText: ""
        signal activated(int index)

        readonly property string resolvedLabel: {
            if (displayText !== "") return displayText
            if (model && currentIndex >= 0 && currentIndex < model.length) return model[currentIndex]
            return "—"
        }

        implicitHeight: 30
        height: 30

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
                    text: dd.resolvedLabel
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
            width: Math.max(dd.width, 180)
            implicitHeight: Math.min(ddList.contentHeight + 10, 260)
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
                    readonly property bool isCurrent: (dd.currentIndex >= 0 ? index === dd.currentIndex : modelData === dd.resolvedLabel)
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
                            color: root.accentPrimary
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

    // Dim backdrop
    Rectangle {
        anchors.fill: parent
        color: root.lightSurface ? "#5E191A1E" : "#A80B0C10"
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    // Soft elevation drop shadow behind panel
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

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 620)
        height: Math.min(parent.height - 48, contentCol.implicitHeight + 40)
        radius: 14
        color: root.panelBg
        border.width: 1
        border.color: root.themeSpec ? root.themeSpec.borderHighlight : "#22FFFFFF"
        scale: root.opened ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }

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

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: contentCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            spacing: 14

            // Header: Title + Active Mode Badge + Refresh Devices + Close
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SvgIcon {
                    name: audioOutputController.dualOutputActive ? "dual-output" : "output-device"
                    size: 18
                    color: root.themeSpec ? root.themeSpec.iconActive : "#F2F2F7"
                }

                Text {
                    text: "音频输出路由"
                    color: root.themeSpec ? root.themeSpec.textPrimary : "#F2F2F7"
                    font.family: Theme.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                // Active engine mode badge
                Rectangle {
                    height: 22
                    width: badgeTxt.implicitWidth + 14
                    radius: 6
                    color: audioOutputController.exclusiveActive
                           ? (root.lightSurface ? "#24B88A24" : "#2AE8C372")
                           : (audioOutputController.dualOutputActive
                              ? Theme.withAlpha(root.accentSoft, 0.22)
                              : root.controlBg)
                    border.width: 1
                    border.color: audioOutputController.exclusiveActive
                                  ? (root.lightSurface ? "#55B88A24" : "#55E8C372")
                                  : (audioOutputController.dualOutputActive
                                     ? Theme.withAlpha(root.accentSoft, 0.50)
                                     : (root.themeSpec ? root.themeSpec.borderSubtle : "#1CFFFFFF"))

                    Text {
                        id: badgeTxt
                        anchors.centerIn: parent
                        text: audioOutputController.modeBadge
                        color: audioOutputController.exclusiveActive
                               ? (root.lightSurface ? "#8E6610" : "#F4D38B")
                               : (audioOutputController.dualOutputActive
                                  ? (root.lightSurface ? root.accentPrimary : "#A6D4FF")
                                  : (root.themeSpec ? root.themeSpec.textSecondary : "#A6A6AE"))
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }
                }

                Item { Layout.fillWidth: true }

                // Refresh WASAPI endpoints
                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: refM.containsMouse ? root.controlHoverBg : root.controlBg
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "refresh"
                        size: 14
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#DCDCE2"
                    }
                    MouseArea {
                        id: refM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: audioOutputController.refreshDevices()
                    }
                }

                Rectangle {
                    width: 28; height: 28; radius: 7
                    color: clsM.containsMouse ? root.controlHoverBg : "transparent"
                    SvgIcon {
                        anchors.centerIn: parent
                        name: "win-close"
                        size: 13
                        color: root.themeSpec ? root.themeSpec.iconDefault : "#C8C8CE"
                    }
                    MouseArea {
                        id: clsM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeRequested()
                    }
                }
            }

            // =================================================================
            // HI-FI AUDIO SIGNAL CHAIN DIAGRAM (Single-Line Architectural Readout)
            //   音源 ──▶ EQ A/B ──▶ WASAPI 独占 / 双路输出
            // =================================================================
            Rectangle {
                Layout.fillWidth: true
                height: 36
                radius: 9
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    // Node 1: Audio Source
                    Row {
                        spacing: 6
                        Layout.alignment: Qt.AlignVCenter

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6; height: 6; radius: 3
                            color: appController.hasActivePlayback ? "#44C98C" : (root.themeSpec ? root.themeSpec.textMuted : "#6C6E78")
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: appController.hasActivePlayback && appController.playingQualityBadge !== ""
                                  ? ("音源 · " + appController.playingQualityBadge)
                                  : "音源 · 32-bit PCM"
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    // Hairline directional arrow 1
                    Row {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 0
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(12, parent.width - 8)
                            height: 1
                            color: root.themeSpec ? root.themeSpec.borderHighlight : "#2CFFFFFF"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "▸"
                            color: root.themeSpec ? root.themeSpec.textMuted : "#787A84"
                            font.pixelSize: 9
                        }
                    }

                    // Node 2: EQ A/B DSP stage
                    Rectangle {
                        height: 22
                        radius: 6
                        implicitWidth: eqNodeTxt.implicitWidth + 14
                        color: eqController.anyChannelEnabled
                               ? Theme.withAlpha(root.accentPrimary, root.lightSurface ? 0.14 : 0.18)
                               : root.controlBg
                        border.width: 1
                        border.color: eqController.anyChannelEnabled
                                      ? Theme.withAlpha(root.accentPrimary, 0.40)
                                      : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF")

                        Text {
                            id: eqNodeTxt
                            anchors.centerIn: parent
                            text: audioOutputController.dualOutputEnabled
                                  ? ("EQ A/B" + (eqController.anyChannelEnabled ? "" : " · 旁通"))
                                  : ("EQ" + (eqController.primaryEnabled ? " · " + eqController.primaryPresetName : " · 旁通"))
                            color: eqController.anyChannelEnabled
                                   ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                   : (root.themeSpec ? root.themeSpec.textMuted : "#8E8E96")
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }
                    }

                    // Hairline directional arrow 2
                    Row {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 0
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(12, parent.width - 8)
                            height: 1
                            color: root.themeSpec ? root.themeSpec.borderHighlight : "#2CFFFFFF"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "▸"
                            color: root.themeSpec ? root.themeSpec.textMuted : "#787A84"
                            font.pixelSize: 9
                        }
                    }

                    // Node 3: WASAPI Exclusive / Dual Output Endpoint
                    Rectangle {
                        height: 22
                        radius: 6
                        implicitWidth: outNodeTxt.implicitWidth + 14
                        color: audioOutputController.exclusiveActive
                               ? (root.lightSurface ? "#24B88A24" : "#26E8C372")
                               : (audioOutputController.dualOutputEnabled
                                  ? Theme.withAlpha(root.accentSoft, 0.20)
                                  : root.controlBg)
                        border.width: 1
                        border.color: audioOutputController.exclusiveActive
                                      ? (root.lightSurface ? "#55B88A24" : "#55E8C372")
                                      : (audioOutputController.dualOutputEnabled
                                         ? Theme.withAlpha(root.accentSoft, 0.45)
                                         : (root.themeSpec ? root.themeSpec.borderSubtle : "#18FFFFFF"))

                        Text {
                            id: outNodeTxt
                            anchors.centerIn: parent
                            text: audioOutputController.dualOutputEnabled
                                  ? "WASAPI 双路输出"
                                  : (audioOutputController.exclusiveActive ? "WASAPI 独占直通" : "WASAPI 共享输出")
                            color: audioOutputController.exclusiveActive
                                   ? (root.lightSurface ? "#8E6610" : "#F4D38B")
                                   : (audioOutputController.dualOutputEnabled
                                      ? (root.lightSurface ? root.accentPrimary : "#A6D4FF")
                                      : (root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"))
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }

            // Route Mode Switcher: Single Route (supports Exclusive) vs Dual Simultaneous (2 Headphones)
            Rectangle {
                Layout.fillWidth: true
                height: 36
                radius: 9
                color: root.controlBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1AFFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 3
                    spacing: 3

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: !audioOutputController.dualOutputEnabled ? root.controlActiveBg : "transparent"

                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            SvgIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "output-device"
                                size: 13
                                color: !audioOutputController.dualOutputEnabled
                                       ? (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "单路输出（音箱 / 耳机）"
                                color: !audioOutputController.dualOutputEnabled
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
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
                        color: audioOutputController.dualOutputEnabled ? root.controlActiveBg : "transparent"

                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            SvgIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "dual-output"
                                size: 13
                                color: audioOutputController.dualOutputEnabled
                                       ? (root.themeSpec ? root.themeSpec.iconActive : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "双人同时输出（独立 EQ）"
                                color: audioOutputController.dualOutputEnabled
                                       ? (root.themeSpec ? root.themeSpec.textPrimary : "#FFFFFF")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2")
                                font.family: Theme.fontFamily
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
                color: root.cardInsetBg
                border.width: 1
                border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF"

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
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                            font.family: Theme.fontFamily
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
                                color: audioOutputController.exclusiveActive
                                       ? (root.lightSurface ? "#8E6610" : "#F4D38B")
                                       : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                            }

                            Rectangle {
                                width: 38; height: 20; radius: 10
                                color: audioOutputController.exclusiveRequested
                                       ? "#D4A84B"
                                       : (root.lightSurface ? "#CBC6BC" : "#2C2E34")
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
                    ThemeDropdown {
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
                            color: eqController.primaryEnabled
                                   ? root.accentPrimary
                                   : (root.lightSurface ? "#CBC6BC" : "#2E3038")
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setChannelEnabled(0, !eqController.primaryEnabled)
                            }
                        }

                        Text {
                            text: "EQ 预设"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }

                        ThemeDropdown {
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
                            color: tuneAM.containsMouse ? root.controlHoverBg : root.controlBg
                            border.width: 1
                            border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF"

                            Text {
                                id: tuneATxt
                                anchors.centerIn: parent
                                text: "调音"
                                color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8ED"
                                font.family: Theme.fontFamily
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
                color: root.cardInsetBg
                border.width: 1
                border.color: audioOutputController.dualOutputActive
                              ? Theme.withAlpha(root.accentSoft, 0.45)
                              : (root.themeSpec ? root.themeSpec.borderSubtle : "#16FFFFFF")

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
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#ECECF2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: audioOutputController.dualOutputActive ? "同步输出中" : "待选择独立设备"
                            color: audioOutputController.dualOutputActive
                                   ? (root.lightSurface ? root.accentPrimary : "#8CC4FF")
                                   : (root.themeSpec ? root.themeSpec.textSecondary : "#8E8E93")
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }
                    }

                    // Device selector B
                    ThemeDropdown {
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
                                color: root.themeSpec ? root.themeSpec.iconDefault : "#C8C8CE"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: audioOutputController.toggleSecondaryMute()
                            }
                        }

                        Text {
                            text: "独立音量"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }

                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: audioOutputController.secondaryMuted ? 0 : audioOutputController.secondaryVolume

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 4; radius: 2
                                color: root.lightSurface ? "#1E191A1E" : "#26FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 2
                                    color: root.accentSoft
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
                            color: root.themeSpec ? root.themeSpec.textPrimary : "#DCDCE2"
                            font.family: Theme.fontFamily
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
                            color: eqController.secondaryEnabled
                                   ? root.accentSoft
                                   : (root.lightSurface ? "#CBC6BC" : "#2E3038")
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: eqController.setChannelEnabled(1, !eqController.secondaryEnabled)
                            }
                        }

                        Text {
                            text: "独立 EQ"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }

                        ThemeDropdown {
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
                            color: tuneBM.containsMouse ? root.controlHoverBg : root.controlBg
                            border.width: 1
                            border.color: root.themeSpec ? root.themeSpec.borderSubtle : "#1EFFFFFF"

                            Text {
                                id: tuneBTxt
                                anchors.centerIn: parent
                                text: "调音"
                                color: root.themeSpec ? root.themeSpec.textPrimary : "#E8E8ED"
                                font.family: Theme.fontFamily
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

                        Text {
                            text: "延迟补偿"
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#9A9AA2"
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }

                        Item {
                            Layout.fillWidth: true
                            height: 20
                            readonly property real ratio: audioOutputController.secondaryDelayMs / 250.0

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 3; radius: 1.5
                                color: root.lightSurface ? "#1A191A1E" : "#22FFFFFF"
                                Rectangle {
                                    width: parent.width * parent.parent.ratio
                                    height: parent.height; radius: 1.5
                                    color: root.themeSpec ? root.themeSpec.textSecondary : "#B4B4BE"
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                function applyDelay(mx) {
                                    var r = Math.max(0, Math.min(1, mx / width))
                                    audioOutputController.secondaryDelayMs = Math.round(r * 50) * 5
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
                            color: root.themeSpec ? root.themeSpec.textSecondary : "#A6A6AE"
                            font.family: Theme.fontFamily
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
                color: root.themeSpec ? root.themeSpec.textMuted : "#8E929E"
                font.family: Theme.fontFamily
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
        }
    }
}
