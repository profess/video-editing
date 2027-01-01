pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// The project's files. They are dragged to the timeline, which the editor window arranges.
Item {
    id: library

    required property EditorSession session
    required property SpeechModel speech
    property alias picker: picker

    /// Positions are in the scene.
    /// `overwrite`: ⌥ is held.
    signal dragged(string assetId, string name, double x, double y, bool overwrite)
    signal dropped
    signal retryRequested(string assetId)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            Layout.leftMargin: 12
            Layout.rightMargin: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Media")
                color: Theme.text
                font.pixelSize: Theme.large
                font.weight: Font.Medium
            }

            BusyIndicator {
                implicitWidth: 18
                implicitHeight: 18
                padding: 0
                visible: library.session.library.importing
                palette.dark: Theme.muted
            }

            AppButton {
                text: qsTr("Add")
                iconName: "plus"
                outlined: true
                onClicked: picker.open()
            }
        }

        Divider {}

        ListView {
            id: list

            Layout.fillWidth: true
            Layout.fillHeight: true
            topMargin: 8
            leftMargin: 8
            bottomMargin: 8
            spacing: 6
            clip: true
            model: library.session.library.media
            ScrollBar.vertical: ScrollBar {}

            Caption {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Drop video, audio or pictures here, or click Add")
            }

            delegate: Rectangle {
                id: row

                required property string assetId
                required property string name
                required property string detail
                required property bool hasVideo
                required property bool isStill
                required property bool silent
                required property bool missing
                required property string indexState
                required property string indexLabel
                required property string indexDetail
                required property string heard

                width: list.width - 16
                height: content.implicitHeight + 16
                radius: Theme.radius
                color: mouse.containsMouse ? Theme.accent : Theme.card
                border.color: row.missing ? Theme.destructive : Theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: name

                MouseArea {
                    id: mouse

                    property bool dragging: false
                    property point start

                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: library.session.proposed ? Qt.ArrowCursor : Qt.OpenHandCursor
                    onPressed: event => start = Qt.point(event.x, event.y)
                    onPositionChanged: event => {
                        if (!pressed || library.session.proposed)
                            return;
                        if (!dragging && Math.hypot(event.x - start.x, event.y - start.y) < 4)
                            return;
                        dragging = true;
                        const at = mapToItem(null, event.x, event.y);
                        library.dragged(row.assetId, row.name, at.x, at.y, event.modifiers & Qt.AltModifier);
                    }
                    onReleased: {
                        if (dragging)
                            library.dropped();
                        dragging = false;
                    }
                    onCanceled: dragging = false
                }

                RowLayout {
                    id: content

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 8

                    Icon {
                        glyph: row.missing ? "triangle-alert" : row.isStill ? "image" : row.hasVideo ? "film" : "music"
                        color: row.missing ? Theme.destructive : Theme.muted
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Text {
                            Layout.fillWidth: true
                            text: row.name
                            color: Theme.text
                            font.pixelSize: Theme.normal
                            font.weight: Font.Medium
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                        }

                        Caption {
                            Layout.fillWidth: true
                            text: row.missing ? qsTr("File missing") : row.detail + (row.silent ? " · " + qsTr("silent") : "")
                            color: row.missing ? Theme.destructive : Theme.muted
                        }

                        Caption {
                            Layout.fillWidth: true
                            visible: !row.missing && row.indexLabel !== ""
                            text: (row.indexState === "ready" ? "✓ " : "") + row.indexLabel
                            color: row.indexState === "ready" ? Theme.ready : row.indexState === "failed" ? Theme.warning : Theme.faint

                            HoverHandler {
                                id: overIndex
                            }

                            ToolTip.visible: overIndex.hovered && row.indexDetail !== ""
                            ToolTip.text: row.indexDetail
                        }

                        // The newest words stay visible.
                        Caption {
                            Layout.fillWidth: true
                            visible: row.heard !== ""
                            text: row.heard
                            elide: Text.ElideLeft
                            maximumLineCount: 1
                            textFormat: Text.PlainText
                            color: Theme.faint
                        }
                    }

                    AppButton {
                        visible: row.missing
                        text: qsTr("Locate…")
                        outlined: true
                        onClicked: {
                            locator.assetId = row.assetId;
                            locator.open();
                        }
                    }

                    AppButton {
                        visible: !row.missing && row.indexState === "failed"
                        iconName: "refresh-cw"
                        tip: qsTr("Index again")
                        onClicked: library.retryRequested(row.assetId)
                    }

                    AppButton {
                        visible: !row.missing
                        opacity: mouse.containsMouse || hovered ? (enabled ? 1 : 0.4) : 0
                        iconName: "plus"
                        tip: qsTr("Add at the playhead")
                        enabled: !library.session.proposed
                        onClicked: library.session.addToTimeline(row.assetId)
                    }
                }
            }
        }

        Divider {
            visible: offer.visible
        }

        SpeechModelCard {
            id: offer

            Layout.fillWidth: true
            Layout.margins: 12
            visible: !speech.ready && list.count > 0
            speech: library.speech
        }
    }

    FileDialog {
        id: picker

        title: qsTr("Add media")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Video, audio and pictures") + " (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.ts *.mts *.mpg *.mpeg *.mp3 *.m4a *.wav *.aac *.flac *.ogg *.opus *.aif *.aiff *.png *.jpg *.jpeg *.heic *.heif *.webp *.tif *.tiff *.bmp)", qsTr("All files") + " (*)"]
        onAccepted: library.session.library.addFiles(selectedFiles)
    }

    FileDialog {
        id: locator

        property string assetId

        title: qsTr("Where is this file now?")
        onAccepted: library.session.library.locate(assetId, selectedFile)
    }
}
