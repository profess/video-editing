pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Popup {
    id: popup

    required property EditorSession session

    width: 330
    height: Math.min(420, Math.max(90, list.contentHeight + 46))
    padding: 0

    background: Rectangle {
        color: Theme.popover
        radius: 8
        border.color: Theme.input
    }

    contentItem: ColumnLayout {
        spacing: 0

        Text {
            Layout.margins: 12
            text: qsTr("History")
            color: Theme.text
            font.pixelSize: 13
            font.weight: Font.Medium
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        ListView {
            id: list

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: popup.session.history
            ScrollBar.vertical: ScrollBar {}

            Caption {
                visible: list.count === 0
                anchors.centerIn: parent
                text: qsTr("No edits yet.")
            }

            delegate: RowLayout {
                id: entry

                required property bool byAgent
                required property string text
                required property string time
                required property bool undone

                width: list.width
                opacity: undone ? 0.45 : 1
                spacing: 8

                Icon {
                    Layout.leftMargin: 12
                    Layout.topMargin: 9
                    Layout.alignment: Qt.AlignTop
                    glyph: entry.byAgent ? "bot" : "user"
                    color: entry.byAgent ? Theme.agent : Theme.muted
                    Accessible.name: entry.byAgent ? qsTr("Agent") : qsTr("You")
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    Layout.bottomMargin: 8
                    Layout.rightMargin: 12
                    spacing: 2

                    Text {
                        Layout.fillWidth: true
                        text: entry.text
                        color: Theme.text
                        font.pixelSize: Theme.normal
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }

                    Caption {
                        text: (entry.byAgent ? qsTr("Agent") : qsTr("You")) + " · " + entry.time + (entry.undone ? " · " + qsTr("undone") : "")
                    }
                }
            }
        }
    }
}
