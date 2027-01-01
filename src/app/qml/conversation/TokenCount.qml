import QtQuick
import QtQuick.Controls.Basic

// How many new tokens a request used: without what the server had in its cache. Resting the mouse
// on it shows everything that was sent.
Caption {
    id: count

    property string before: ""
    property real tokens: 0
    property string details: ""

    text: before + (tokens > 0 ? qsTr("%1 new tokens").arg(tokens.toLocaleString(Qt.locale(), "f", 0)) : "")
    ToolTip.visible: over.hovered && details !== ""
    ToolTip.delay: 500
    ToolTip.text: details

    HoverHandler {
        id: over
    }
}
