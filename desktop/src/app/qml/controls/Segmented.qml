pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// One of a few choices, side by side. `options` is a list of { value, label }.
Row {
    id: control

    property var options: []
    property var value

    signal chosen(var value)

    spacing: 0

    Repeater {
        model: control.options

        AppButton {
            required property var modelData

            text: modelData.label
            outlined: true
            checked: control.value === modelData.value
            onClicked: control.chosen(modelData.value)
        }
    }
}
