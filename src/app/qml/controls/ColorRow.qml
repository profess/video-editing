import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

// A colour and its name; with `removable` it may also be absent, which is an empty value.
RowLayout {
    id: row

    property string label
    property string value
    property bool removable: false
    property bool readOnly: false

    /// "#RRGGBB", or "none" to remove it.
    signal chosen(string color)

    Caption {
        Layout.fillWidth: true
        text: row.label
        color: Theme.text
    }

    AppButton {
        visible: row.removable && row.value !== ""
        implicitHeight: 22
        implicitWidth: 22
        iconName: "x"
        tip: qsTr("None")
        enabled: !row.readOnly
        onClicked: row.chosen("none")
    }

    Rectangle {
        Layout.preferredWidth: 46
        Layout.preferredHeight: 24
        radius: 5
        color: row.value || "transparent"
        border.color: Theme.input
        Accessible.role: Accessible.Button
        Accessible.name: row.label

        TapHandler {
            enabled: !row.readOnly
            onTapped: {
                chooser.selectedColor = row.value || "#FFD60A";
                chooser.open();
            }
        }
    }

    ColorDialog {
        id: chooser

        onAccepted: row.chosen(selectedColor.toString().toUpperCase())
    }
}
