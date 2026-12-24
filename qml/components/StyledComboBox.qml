import QtQuick
import QtQuick.Controls

ComboBox {
    id: control

    implicitHeight: 30
    font.pixelSize: 12

    background: Rectangle {
        radius: 7
        color: control.pressed
               ? "#28FFFFFF"
               : (control.hovered ? "#1DFFFFFF" : "#12FFFFFF")
        border.width: 1
        border.color: control.popup.visible ? "#34FFFFFF" : "#14FFFFFF"
        Behavior on color { ColorAnimation { duration: 130 } }
    }

    contentItem: Text {
        leftPadding: 10
        rightPadding: 24
        text: control.displayText
        color: "#E5E5EA"
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: SvgIcon {
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron-down"
        size: 12
        color: control.hovered ? "#FFFFFF" : "#8E8E93"
    }

    delegate: ItemDelegate {
        id: itemDelegate
        width: ListView.view ? ListView.view.width : control.width
        height: 32
        highlighted: control.highlightedIndex === index

        contentItem: Row {
            spacing: 8
            leftPadding: 6
            rightPadding: 6

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 5
                height: 5
                radius: 2.5
                color: "#F2F2F7"
                opacity: control.currentIndex === index ? 1.0 : 0.0
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(40, itemDelegate.width - 28)
                text: control.textRole
                      ? (Array.isArray(control.model) ? modelData[control.textRole] : model[control.textRole])
                      : modelData
                color: control.currentIndex === index ? "#FFFFFF" : "#C8C8CE"
                font.pixelSize: 12
                font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
        }

        background: Rectangle {
            radius: 6
            color: itemDelegate.hovered || itemDelegate.highlighted
                   ? "#22FFFFFF"
                   : (control.currentIndex === index ? "#12FFFFFF" : "transparent")
        }
    }

    popup: Popup {
        y: control.height + 5
        width: Math.max(control.width, 160)
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 300)
        padding: 5

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds

            ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            radius: 10
            color: "#F51C1C1F"
            border.width: 1
            border.color: "#26FFFFFF"
        }
    }
}
