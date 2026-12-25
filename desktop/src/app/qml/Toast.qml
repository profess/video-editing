import QtQuick

// Messages for the user, one at a time, for a few seconds.
Rectangle {
    id: toast

    function show(text) {
        label.text = text;
        opacity = 1;
        timer.restart();
    }

    width: Math.min(label.implicitWidth, 520) + 32
    height: label.height + 20
    radius: 8
    color: Theme.popover
    border.color: Theme.input
    opacity: 0
    visible: opacity > 0
    z: 100

    Behavior on opacity {
        NumberAnimation {
            duration: 150
        }
    }

    Text {
        id: label

        anchors.centerIn: parent
        width: Math.min(implicitWidth, 520)
        wrapMode: Text.Wrap
        color: Theme.text
        font.pixelSize: 13
        textFormat: Text.PlainText
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    Timer {
        id: timer

        interval: 5000
        onTriggered: toast.opacity = 0
    }

    TapHandler {
        onTapped: toast.opacity = 0
    }
}
