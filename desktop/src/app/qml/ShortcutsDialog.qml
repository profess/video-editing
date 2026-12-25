pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

AppDialog {
    id: dialog

    title: qsTr("Keyboard shortcuts")
    width: 480
    closePolicy: AppDialog.CloseOnEscape | AppDialog.CloseOnPressOutside

    contentItem: GridLayout {
        columns: 2
        columnSpacing: 24
        rowSpacing: 7

        Repeater {
            model: [].concat(...[["Space", qsTr("Play / pause")], ["← / →", qsTr("Previous / next frame")], ["Home / End", qsTr("Go to start / end")], ["S", qsTr("Split at playhead")], ["T", qsTr("Add text at playhead")], ["Delete", qsTr("Delete selection")], ["⇧ Delete", qsTr("Ripple delete clip")], ["⌘Z / ⇧⌘Z", qsTr("Undo / redo")], ["Esc", qsTr("Clear selection")], ["⌘ scroll, or pinch", qsTr("Zoom timeline")], ["⇧ while trimming", qsTr("Ripple trim")], ["⌘↩", qsTr("Send the request to the agent")], ["⇧⇥", qsTr("Switch agent mode (Normal / Plan), in the request box")], ["?", qsTr("Show shortcuts")]])

            Text {
                required property string modelData
                required property int index

                Layout.fillWidth: index % 2 === 1
                text: modelData
                color: index % 2 ? Theme.muted : Theme.text
                font.pixelSize: Theme.normal
                wrapMode: Text.Wrap
            }
        }
    }
}
