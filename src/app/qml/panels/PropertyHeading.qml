import QtQuick
import QtQuick.Layouts

// The title of a group of properties, with a button that sets them all back.
RowLayout {
    id: heading

    property alias text: name.text
    property bool readOnly: false
    property bool resettable: true

    signal reset

    Layout.topMargin: 6

    Text {
        id: name

        Layout.fillWidth: true
        color: Theme.text
        font.pixelSize: 13
        font.weight: Font.Medium
    }

    AppButton {
        text: qsTr("Reset")
        enabled: heading.resettable && !heading.readOnly
        onClicked: heading.reset()
    }
}
