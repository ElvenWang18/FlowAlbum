import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property bool opened: false
    property var pages: []
    property int currentIndex: 0
    property bool spreadMode: false
    property real zoomScale: 1.0
    property real panX: 0
    property real panY: 0
    property bool hudVisible: true

    visible: opacity > 0.005
    opacity: opened ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    function open(pageList, startIndex) {
        if (!pageList || pageList.length === 0) return
        pages = pageList
        currentIndex = Math.max(0, Math.min(startIndex || 0, pageList.length - 1))
        spreadMode = false
        resetView()
        opened = true
        wakeHud()
        root.forceActiveFocus()
    }

    function close() {
        opened = false
    }

    function resetView() {
        zoomScale = 1.0
        panX = 0
        panY = 0
    }

    function wakeHud() {
        hudVisible = true
        hudTimer.restart()
    }

    function nextPage() {
        if (pages.length === 0) return
        var step = spreadMode ? 2 : 1
        if (currentIndex + step < pages.length) {
            currentIndex += step
            resetView()
        }
        wakeHud()
    }

    function prevPage() {
        if (pages.length === 0) return
        var step = spreadMode ? 2 : 1
        if (currentIndex > 0) {
            currentIndex = Math.max(0, currentIndex - step)
            resetView()
        }
        wakeHud()
    }

    function jumpToPage(idx) {
        if (idx < 0 || idx >= pages.length) return
        currentIndex = spreadMode ? (idx - (idx % 2)) : idx
        resetView()
        wakeHud()
    }

    function setZoom(targetScale) {
        zoomScale = Math.max(1.0, Math.min(4.0, targetScale))
        if (zoomScale <= 1.01) {
            zoomScale = 1.0
            panX = 0
            panY = 0
        }
        wakeHud()
    }

    Timer {
        id: hudTimer
        interval: 2800
        onTriggered: {
            if (!topBarHover.hovered && !stripHover.hovered) {
                root.hudVisible = false
            }
        }
    }

    Keys.onPressed: function(event) {
        if (!root.opened) return
        if (event.key === Qt.Key_Escape) {
            root.close()
            event.accepted = true
        } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
            root.nextPage()
            event.accepted = true
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
            root.prevPage()
            event.accepted = true
        } else if (event.key === Qt.Key_S) {
            root.spreadMode = !root.spreadMode
            root.resetView()
            root.wakeHud()
            event.accepted = true
        } else if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) {
            root.setZoom(root.zoomScale + 0.4)
            event.accepted = true
        } else if (event.key === Qt.Key_Minus) {
            root.setZoom(root.zoomScale - 0.4)
            event.accepted = true
        } else if (event.key === Qt.Key_0) {
            root.resetView()
            event.accepted = true
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#F40A0A0D"
    }

    // Main viewport with wheel zoom, double-click zoom, and drag pan
    Item {
        id: stage
        anchors.fill: parent
        clip: true

        Item {
            id: canvasGroup
            width: Math.max(200, stage.width - 96)
            height: Math.max(200, stage.height - 136)
            x: (stage.width - width) / 2 + root.panX
            y: (stage.height - height) / 2 + root.panY
            scale: root.zoomScale

            Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

            Image {
                anchors.fill: parent
                visible: !root.spreadMode && root.pages.length > 0
                source: (!root.spreadMode && root.currentIndex < root.pages.length)
                        ? root.pages[root.currentIndex].url
                        : ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                mipmap: true
                smooth: true
                cache: false
                sourceSize.width: 2400
                sourceSize.height: 2400
            }

            Row {
                anchors.centerIn: parent
                width: parent.width
                height: parent.height
                spacing: 10
                visible: root.spreadMode && root.pages.length > 0

                Image {
                    width: (parent.width - 10) / 2
                    height: parent.height
                    source: (root.spreadMode && root.currentIndex < root.pages.length)
                            ? root.pages[root.currentIndex].url
                            : ""
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignRight
                    asynchronous: true
                    mipmap: true
                    smooth: true
                    cache: false
                    sourceSize.width: 1800
                    sourceSize.height: 1800
                }

                Image {
                    width: (parent.width - 10) / 2
                    height: parent.height
                    source: (root.spreadMode && (root.currentIndex + 1) < root.pages.length)
                            ? root.pages[root.currentIndex + 1].url
                            : ""
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    asynchronous: true
                    mipmap: true
                    smooth: true
                    cache: false
                    sourceSize.width: 1800
                    sourceSize.height: 1800
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            property real lastX: 0
            property real lastY: 0
            cursorShape: root.zoomScale > 1.01 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor

            onPressed: function(mouse) {
                lastX = mouse.x
                lastY = mouse.y
                root.wakeHud()
            }
            onPositionChanged: function(mouse) {
                root.wakeHud()
                if (pressed && root.zoomScale > 1.01) {
                    var dx = mouse.x - lastX
                    var dy = mouse.y - lastY
                    lastX = mouse.x
                    lastY = mouse.y
                    var maxPanX = (stage.width * (root.zoomScale - 1.0)) * 0.55 + 80
                    var maxPanY = (stage.height * (root.zoomScale - 1.0)) * 0.55 + 80
                    root.panX = Math.max(-maxPanX, Math.min(maxPanX, root.panX + dx))
                    root.panY = Math.max(-maxPanY, Math.min(maxPanY, root.panY + dy))
                }
            }
            onDoubleClicked: {
                if (root.zoomScale > 1.05) root.resetView()
                else root.setZoom(2.2)
            }
            onWheel: function(wheel) {
                var factor = wheel.angleDelta.y > 0 ? 1.18 : (1.0 / 1.18)
                root.setZoom(root.zoomScale * factor)
            }
        }
    }

    // Left / Right page turn SVG buttons
    Rectangle {
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        width: 42
        height: 42
        radius: 21
        color: prevPageMouse.containsMouse ? "#32FFFFFF" : "#18FFFFFF"
        border.width: 1
        border.color: "#22FFFFFF"
        opacity: (root.hudVisible && root.currentIndex > 0) ? 1.0 : 0.0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: 200 } }

        SvgIcon {
            anchors.centerIn: parent
            name: "chevron-left"
            size: 20
            color: "#FFFFFF"
        }
        MouseArea {
            id: prevPageMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.prevPage()
        }
    }

    Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        width: 42
        height: 42
        radius: 21
        color: nextPageMouse.containsMouse ? "#32FFFFFF" : "#18FFFFFF"
        border.width: 1
        border.color: "#22FFFFFF"
        opacity: (root.hudVisible && (root.currentIndex + (root.spreadMode ? 2 : 1)) < root.pages.length) ? 1.0 : 0.0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: 200 } }

        SvgIcon {
            anchors.centerIn: parent
            name: "chevron-right"
            size: 20
            color: "#FFFFFF"
        }
        MouseArea {
            id: nextPageMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.nextPage()
        }
    }

    // Auto-hiding Top Cinema Bar
    Rectangle {
        id: topBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 58
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#D40A0A0D" }
            GradientStop { position: 1.0; color: "#000A0A0D" }
        }
        opacity: root.hudVisible ? 1.0 : 0.0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: 220 } }

        HoverHandler { id: topBarHover }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            spacing: 12

            Text {
                text: {
                    if (root.pages.length === 0) return ""
                    if (root.spreadMode && (root.currentIndex + 1) < root.pages.length) {
                        return (root.currentIndex + 1) + "–" + (root.currentIndex + 2) + " / " + root.pages.length
                    }
                    return (root.currentIndex + 1) + " / " + root.pages.length
                }
                color: "#F5F5F7"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                font.features: ({ "tnum": 1 })
            }

            Text {
                Layout.fillWidth: true
                text: (root.currentIndex >= 0 && root.currentIndex < root.pages.length)
                      ? root.pages[root.currentIndex].fileName
                      : ""
                color: "#8E8E93"
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }

            // Zoom badge
            Rectangle {
                visible: root.zoomScale > 1.02
                height: 28
                width: zoomLbl.implicitWidth + 18
                radius: 8
                color: "#22FFFFFF"
                border.width: 1
                border.color: "#2CFFFFFF"

                Text {
                    id: zoomLbl
                    anchors.centerIn: parent
                    text: Math.round(root.zoomScale * 100) + "%"
                    color: "#F2F2F7"
                    font.pixelSize: 11
                    font.features: ({ "tnum": 1 })
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.resetView()
                }
            }

            // Single vs Spread toggle with SVG icon
            Rectangle {
                visible: root.pages.length > 1
                height: 30
                width: spreadRow.implicitWidth + 18
                radius: 8
                color: root.spreadMode ? "#30FFFFFF" : "#18FFFFFF"
                border.width: 1
                border.color: root.spreadMode ? "#48FFFFFF" : "#22FFFFFF"

                Row {
                    id: spreadRow
                    anchors.centerIn: parent
                    spacing: 6
                    SvgIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: root.spreadMode ? "spread" : "single-page"
                        size: 14
                        color: "#F2F2F7"
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: root.width >= 500
                        text: root.spreadMode ? "双页" : "单页"
                        color: "#F2F2F7"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.spreadMode = !root.spreadMode
                        if (root.spreadMode) {
                            root.currentIndex = root.currentIndex - (root.currentIndex % 2)
                        }
                        root.resetView()
                        root.wakeHud()
                    }
                }
            }

            // Close lightbox SVG
            Rectangle {
                width: 32
                height: 32
                radius: 8
                color: closeLbMouse.containsMouse ? "#32FFFFFF" : "#18FFFFFF"
                border.width: 1
                border.color: "#22FFFFFF"

                SvgIcon {
                    anchors.centerIn: parent
                    name: "win-close"
                    size: 14
                    color: "#F2F2F7"
                }
                MouseArea {
                    id: closeLbMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.close()
                }
            }
        }
    }

    // Auto-hiding Bottom Thumbnail Filmstrip
    Rectangle {
        id: thumbStrip
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 16
        width: Math.min(parent.width - 48, thumbList.contentWidth + 20)
        height: 70
        radius: 12
        color: "#DC121215"
        border.width: 1
        border.color: "#22FFFFFF"
        opacity: (root.hudVisible && root.pages.length > 1) ? 1.0 : 0.0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: 220 } }

        HoverHandler { id: stripHover }

        ListView {
            id: thumbList
            anchors.fill: parent
            anchors.margins: 8
            orientation: ListView.Horizontal
            spacing: 8
            clip: true
            model: root.pages
            currentIndex: root.currentIndex
            highlightMoveDuration: 220

            delegate: Rectangle {
                required property int index
                required property var modelData

                readonly property bool isSelected: index === root.currentIndex ||
                                                   (root.spreadMode && index === root.currentIndex + 1)

                width: 54
                height: 54
                radius: 6
                color: "#1E1E22"
                border.width: isSelected ? 2 : 1
                border.color: isSelected ? "#FFFFFF" : "#20FFFFFF"
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    source: modelData.url
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 140
                    sourceSize.height: 140
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.jumpToPage(index)
                }
            }
        }
    }
}
