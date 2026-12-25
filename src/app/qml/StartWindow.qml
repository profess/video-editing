pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Shown while no project is open: the recent ones, and buttons for a new or another one.
Item {
    id: start

    required property AppController app

    signal createRequested
    signal openRequested

    ColumnLayout {
        anchors.centerIn: parent
        width: 560
        height: parent.height - 120
        spacing: 16

        RowLayout {
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Projects")
                color: Theme.text
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }

            AppButton {
                text: qsTr("Open…")
                outlined: true
                onClicked: start.openRequested()
            }

            AppButton {
                text: qsTr("New project")
                iconName: "plus"
                primary: true
                onClicked: start.createRequested()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.card
            radius: 10
            border.color: Theme.border

            Caption {
                anchors.centerIn: parent
                visible: list.count === 0
                text: qsTr("No projects yet. Make one to begin.")
                font.pixelSize: 13
            }

            ListView {
                id: list

                anchors.fill: parent
                anchors.margins: 6
                clip: true
                model: start.app.recentProjects

                delegate: Rectangle {
                    id: row

                    required property var modelData

                    width: list.width
                    height: 52
                    radius: 6
                    color: hover.hovered ? Theme.hover : "transparent"

                    HoverHandler {
                        id: hover
                    }

                    TapHandler {
                        enabled: !row.modelData.missing
                        onTapped: start.app.open(row.modelData.url)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 10

                        Icon {
                            glyph: row.modelData.missing ? "triangle-alert" : "film"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                Layout.fillWidth: true
                                text: row.modelData.name
                                color: row.modelData.missing ? Theme.muted : Theme.text
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }

                            Caption {
                                Layout.fillWidth: true
                                text: row.modelData.missing ? qsTr("Missing") + " · " + row.modelData.folder : row.modelData.folder
                                elide: Text.ElideMiddle
                            }
                        }

                        AppButton {
                            visible: hover.hovered
                            iconName: row.modelData.missing ? "x" : "trash-2"
                            tip: row.modelData.missing ? qsTr("Remove from this list") : qsTr("Move to Trash…")
                            onClicked: {
                                if (row.modelData.missing) {
                                    start.app.forget(row.modelData.url);
                                } else {
                                    confirm.project = row.modelData;
                                    confirm.open();
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: confirm

        property var project: ({})

        title: qsTr("Move “%1” to the Trash?").arg(project.name ?? "")
        text: qsTr("Its videos and sounds stay where they are.")
        action: qsTr("Move to Trash")
        onAccepted: start.app.moveToTrash(project.url)
    }
}
