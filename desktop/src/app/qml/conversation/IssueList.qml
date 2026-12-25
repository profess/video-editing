pragma ComponentBehavior: Bound

import QtQuick

// Likely mistakes that the agent left. A click moves the playhead there.
Column {
    id: list

    required property EditorSession session
    property var issues: []

    visible: issues.length > 0
    spacing: 4

    Caption {
        text: qsTr("Worth checking")
        color: Theme.warning
    }

    Repeater {
        model: list.issues

        Text {
            id: issue

            required property var modelData

            width: list.width
            text: "•  " + modelData.text
            color: over.hovered ? Theme.text : Theme.muted
            font.pixelSize: Theme.normal
            font.underline: over.hovered
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.Link
            Accessible.name: modelData.text

            HoverHandler {
                id: over

                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                onTapped: list.session.playback.seek(issue.modelData.atMs)
            }
        }
    }
}
