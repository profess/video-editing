import QtQuick
import QtQuick.Controls.Basic

Switch {
    id: control

    focusPolicy: Qt.NoFocus
    padding: 0
    opacity: enabled ? 1 : 0.4

    indicator: Rectangle {
        implicitWidth: 30
        implicitHeight: 17
        radius: 9
        color: control.checked ? Theme.primary : Theme.input

        Rectangle {
            x: control.checked ? parent.width - width - 2 : 2
            anchors.verticalCenter: parent.verticalCenter
            width: 13
            height: 13
            radius: 7
            color: control.checked ? Theme.primaryText : Theme.text

            Behavior on x {
                NumberAnimation {
                    duration: 80
                }
            }
        }
    }
}
