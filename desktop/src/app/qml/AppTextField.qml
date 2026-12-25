import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field

    implicitHeight: 30
    color: Theme.text
    placeholderTextColor: Theme.faint
    font.pixelSize: 13
    selectByMouse: true

    background: Rectangle {
        radius: Theme.radius
        color: Theme.card
        border.color: field.activeFocus ? Theme.faint : Theme.input
    }
}
