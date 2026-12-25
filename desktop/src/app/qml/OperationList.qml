pragma ComponentBehavior: Bound

import QtQuick

// What the agent did, in plain words.
Column {
    id: list

    property var operations: []
    property bool struck: false

    visible: operations.length > 0
    spacing: 3

    Repeater {
        model: list.operations

        Text {
            required property string modelData

            width: list.width
            text: "•  " + modelData
            color: Theme.muted
            font.pixelSize: Theme.normal
            font.strikeout: list.struck
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
    }
}
