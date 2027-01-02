pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// One of a few choices, side by side. `options` is a list of { value, label }, and `disabled` for what
// can't be chosen now.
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
            enabled: !modelData.disabled
            outlined: true
            // Five still fit the inspector.
            implicitWidth: implicitContentWidth + (control.options.length > 4 ? 14 : 20)
            checked: control.value === modelData.value
            onClicked: control.chosen(modelData.value)
        }
    }
}
