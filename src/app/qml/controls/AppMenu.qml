import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu

    padding: 4

    background: Rectangle {
        implicitWidth: 170
        color: Theme.popover
        radius: 8
        border.color: Theme.input
    }

    delegate: MenuItem {
        id: item

        implicitHeight: 28
        opacity: enabled ? 1 : 0.4

        contentItem: Text {
            text: item.text
            color: Theme.text
            font.pixelSize: Theme.normal
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 5
            color: item.highlighted ? Theme.hover : "transparent"
        }
    }
}
