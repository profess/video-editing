import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A track's name and switches, left of its clips.
Rectangle {
    id: header

    required property string trackId
    required property string name
    required property string kind
    required property bool locked
    required property bool syncLock
    required property bool hidden
    required property bool muted
    required property bool solo
    required property bool isMain
    required property bool canDelete
    required property bool canMoveUp
    required property bool canMoveDown
    required property bool empty
    required property int volumePercent
    required property int panPercent
    required property int duckPercent
    property EditorSession session

    color: Theme.card

    component Toggle: AppButton {
        implicitHeight: 20
        implicitWidth: implicitContentWidth + 10
        font.pixelSize: 10
        tint: checked ? Theme.text : Theme.muted
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 6
        anchors.topMargin: 6
        anchors.bottomMargin: 6
        spacing: 2

        RowLayout {
            spacing: 4

            Icon {
                glyph: header.kind === "video" ? "film" : header.kind === "audio" ? "music" : "type"
                sourceSize: Qt.size(12, 12)
            }

            TextField {
                id: field

                Layout.fillWidth: true
                implicitHeight: 22
                padding: 2
                leftPadding: 4
                text: header.name
                maximumLength: 64
                readOnly: header.session.proposed
                color: Theme.text
                font.pixelSize: Theme.normal
                selectByMouse: true
                Accessible.name: qsTr("Name of %1").arg(header.name)
                onAccepted: focus = false
                onEditingFinished: {
                    const wanted = text.trim();
                    if (wanted && wanted !== header.name)
                        header.session.changeTrack(header.trackId, {
                            name: wanted
                        });
                    text = Qt.binding(() => header.name);
                }
                Keys.onEscapePressed: {
                    text = Qt.binding(() => header.name);
                    focus = false;
                }

                background: Rectangle {
                    radius: 4
                    color: field.activeFocus ? Theme.accent : "transparent"
                }
            }

            Caption {
                visible: header.isMain
                text: qsTr("Main")
                font.pixelSize: 9
            }

            AppButton {
                objectName: "trackSound"
                visible: header.kind !== "overlay"
                implicitHeight: 20
                implicitWidth: 22
                iconName: "volume-2"
                tip: qsTr("Sound of %1").arg(header.name)
                // Bright if something differs from the usual.
                tint: header.volumePercent !== 100 || header.panPercent !== 0 || header.duckPercent !== 0 ? Theme.text : Theme.faint
                onClicked: sound.open()

                TrackSoundPopup {
                    id: sound

                    y: parent.height
                    session: header.session
                    trackId: header.trackId
                    volumePercent: header.volumePercent
                    panPercent: header.panPercent
                    duckPercent: header.duckPercent
                }
            }

            AppButton {
                implicitHeight: 20
                implicitWidth: 22
                iconName: "ellipsis"
                tip: qsTr("Manage %1").arg(header.name)
                enabled: !header.session.proposed
                onClicked: menu.open()

                AppMenu {
                    id: menu

                    y: parent.height

                    Action {
                        text: qsTr("Move up")
                        enabled: header.canMoveUp
                        onTriggered: header.session.moveTrack(header.trackId, true)
                    }

                    Action {
                        text: qsTr("Move down")
                        enabled: header.canMoveDown
                        onTriggered: header.session.moveTrack(header.trackId, false)
                    }

                    Action {
                        text: qsTr("Delete")
                        enabled: header.canDelete
                        onTriggered: {
                            if (header.empty)
                                header.session.deleteTrack(header.trackId);
                            else
                                confirm.open();
                        }
                    }
                }
            }
        }

        Row {
            spacing: 1

            Toggle {
                visible: header.kind !== "audio"
                text: qsTr("Hide")
                tip: qsTr("Leave this track out of the picture")
                checked: header.hidden
                enabled: !header.session.proposed
                onClicked: header.session.changeTrack(header.trackId, {
                    hidden: !header.hidden
                })
            }

            Toggle {
                visible: header.kind !== "overlay"
                text: qsTr("Mute")
                tip: qsTr("Leave this track out of the sound")
                checked: header.muted
                enabled: !header.session.proposed
                onClicked: header.session.changeTrack(header.trackId, {
                    muted: !header.muted
                })
            }

            Toggle {
                text: qsTr("Solo")
                tip: qsTr("Preview only this track. Does not change the project.")
                checked: header.solo
                onClicked: header.session.toggleSolo(header.trackId)
            }

            Toggle {
                text: qsTr("Lock")
                tip: qsTr("Protect this track from edits")
                checked: header.locked
                enabled: !header.session.proposed
                onClicked: header.session.changeTrack(header.trackId, {
                    locked: !header.locked
                })
            }

            Toggle {
                text: qsTr("Sync")
                tip: qsTr("Move with ripple edits on other tracks")
                checked: header.syncLock
                enabled: !header.session.proposed
                onClicked: header.session.changeTrack(header.trackId, {
                    sync_lock: !header.syncLock
                })
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.border
    }

    ConfirmDialog {
        id: confirm

        title: qsTr("Delete %1?").arg(header.name)
        text: qsTr("This removes the track and its items. You can undo the edit.")
        action: qsTr("Delete track")
        onAccepted: header.session.deleteTrack(header.trackId)
    }
}
