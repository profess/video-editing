import QtQuick
import QtQuick.Controls.Basic

// How many tokens a request used. Resting the mouse on it shows the details.
Caption {
    id: count

    property string before: ""
    property real tokens: 0
    property string details: ""

    text: before + (tokens > 0 ? qsTr("%1 tokens").arg(tokens.toLocaleString(Qt.locale(), "f", 0)) : "")
    ToolTip.visible: over.hovered && details !== ""
    ToolTip.delay: 500
    ToolTip.text: details

    HoverHandler {
        id: over
    }
}
