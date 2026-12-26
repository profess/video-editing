import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A time that commits once, on Return or when it loses the focus. Esc brings back the old one.
ColumnLayout {
    id: field

    required property EditorSession session
    property string label
    property double value: 0
    property bool readOnly: false
    property bool invalid: false

    signal committed(double ms)

    function show() {
        input.text = session.formatTime(value);
        invalid = false;
    }

    function commit() {
        const ms = session.parseTime(input.text);
        if (ms < 0) {
            invalid = true;
            return;
        }
        const changed = ms !== value;
        input.text = session.formatTime(ms);
        invalid = false;
        if (changed) {
            committed(ms);
            show();  // the edit may have been refused or adjusted
        }
    }

    spacing: 5
    onValueChanged: show()
    Component.onCompleted: show()

    Caption {
        text: field.label
    }

    TextField {
        id: input

        Layout.fillWidth: true
        implicitHeight: 30
        readOnly: field.readOnly
        opacity: readOnly ? 0.5 : 1
        color: Theme.text
        font.family: "Menlo"
        font.pixelSize: Theme.normal
        selectByMouse: true
        Accessible.name: field.label
        onEditingFinished: field.commit()
        onAccepted: focus = false
        Keys.onEscapePressed: {
            field.show();
            focus = false;
        }

        background: Rectangle {
            radius: Theme.radius
            color: Theme.card
            border.color: field.invalid ? Theme.destructive : input.activeFocus ? Theme.faint : Theme.input
        }
    }
}
