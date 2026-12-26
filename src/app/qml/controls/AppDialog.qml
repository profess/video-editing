import QtQuick
import QtQuick.Controls.Basic

Dialog {
    id: dialog

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: 20
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: Theme.popover
        radius: 10
        border.color: Theme.input
    }
    header: Text {
        text: dialog.title
        color: Theme.text
        font.pixelSize: 16
        font.weight: Font.DemiBold
        topPadding: 20
        leftPadding: 20
        rightPadding: 20
    }
    Overlay.modal: Rectangle {
        color: "#99000000"
    }
}
