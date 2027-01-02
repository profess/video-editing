pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The open project: library, preview, inspector and agent, and the timeline below them.
Item {
    id: editor

    required property EditorSession session
    required property AgentController agent
    required property Indexer indexer
    required property MadeFilesMaker maker
    required property SpeechModel speech
    readonly property alias timeline: timeline
    readonly property alias library: library
    readonly property alias exporter: exporter
    readonly property alias loudness: loudness

    function showHistory() {
        history.open();
    }

    /// Of an SRT or VTT file.
    function addCaptions(file) {
        if (session.captions.exist) {
            replaceCaptions.file = file;
            replaceCaptions.open();
        } else {
            session.addCaptionsFrom(file);
        }
    }

    signal closeRequested
    signal shortcutsRequested
    signal settingsRequested

    /// 0: inspector, 1: agent.
    function showTab(index) {
        side.currentIndex = index;
    }

    component Handle: Rectangle {
        implicitWidth: 5
        implicitHeight: 5
        color: SplitHandle.pressed ? Theme.input : SplitHandle.hovered ? Theme.hover : Theme.background
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            spacing: 4

            AppButton {
                iconName: "arrow-left"
                tip: qsTr("Back to projects")
                onClicked: editor.closeRequested()
            }

            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                text: editor.session.title
                color: Theme.text
                font.pixelSize: Theme.large
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }

            AppButton {
                iconName: "undo-2"
                tip: qsTr("Undo (⌘Z)")
                enabled: editor.session.canUndo
                onClicked: editor.session.undo()
            }

            AppButton {
                iconName: "redo-2"
                tip: qsTr("Redo (⇧⌘Z)")
                enabled: editor.session.canRedo
                onClicked: editor.session.redo()
            }

            AppButton {
                iconName: "history"
                tip: qsTr("Edit history")
                onClicked: history.opened ? history.close() : history.open()

                HistoryPopup {
                    id: history

                    session: editor.session
                    x: parent.width - width
                    y: parent.height + 4
                }
            }

            AppButton {
                iconName: "keyboard"
                tip: qsTr("Keyboard shortcuts (?)")
                onClicked: editor.shortcutsRequested()
            }

            AppButton {
                Layout.leftMargin: 6
                text: exporter.running ? qsTr("Exporting %1 %").arg(Math.floor(exporter.progress * 100)) : exporter.waiting ? qsTr("Export waits…") : qsTr("Export")
                iconName: "download"
                primary: true
                onClicked: exporter.running || exporter.waiting ? exporter.open() : exporter.begin()
            }
        }

        Divider {}

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical
            handle: Handle {}

            SplitView {
                SplitView.fillHeight: true
                SplitView.minimumHeight: 200
                orientation: Qt.Horizontal
                handle: Handle {}

                LibraryPanel {
                    id: library

                    SplitView.preferredWidth: 270
                    SplitView.minimumWidth: 190
                    session: editor.session
                    speech: editor.speech
                    onRetryRequested: assetId => editor.indexer.retry(assetId)
                    onDragged: (assetId, name, x, y, overwrite) => {
                        const at = editor.mapFromItem(null, x, y);
                        label.x = at.x + 12;
                        label.y = at.y + 8;
                        label.text = name;
                        label.visible = !timeline.dragMedia(assetId, x, y, overwrite);
                    }
                    onDropped: {
                        label.visible = false;
                        timeline.controller.dropMedia();
                    }
                }

                PreviewPanel {
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 320
                    session: editor.session
                }

                Item {
                    SplitView.preferredWidth: 340
                    SplitView.minimumWidth: 280

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.preferredHeight: 40
                            Layout.leftMargin: 8
                            spacing: 4

                            Repeater {
                                model: [qsTr("Inspector"), qsTr("Agent")]

                                AppButton {
                                    required property string modelData
                                    required property int index

                                    text: modelData
                                    checked: side.currentIndex === index
                                    onClicked: side.currentIndex = index
                                }
                            }
                        }

                        Divider {}

                        StackLayout {
                            id: side

                            // Opens on the agent. `showTab` lists the indexes.
                            currentIndex: 1

                            InspectorPanel {
                                objectName: "inspector"
                                session: editor.session
                                maker: editor.maker
                            }

                            AgentPanel {
                                agent: editor.agent
                                session: editor.session
                                onSettingsRequested: editor.settingsRequested()
                            }
                        }
                    }
                }
            }

            TimelinePanel {
                id: timeline

                SplitView.preferredHeight: 330
                SplitView.minimumHeight: 150
                agentEditing: editor.agent.editing
                session: editor.session
                maker: editor.maker
            }
        }
    }

    ExportDialog {
        id: exporter

        session: editor.session
        maker: editor.maker
        reviewing: editor.session.proposed
    }

    ConfirmDialog {
        id: replaceCaptions

        property url file

        objectName: "replaceCaptions"
        title: qsTr("Replace the captions?")
        text: qsTr("This replaces the present captions, also those you corrected.")
        action: qsTr("Replace")
        onAccepted: editor.session.addCaptionsFrom(file)
    }

    LoudnessDialog {
        id: loudness

        session: editor.session
    }

    Text {
        id: label

        visible: false
        color: Theme.text
        font.pixelSize: Theme.normal
        z: 10
    }

    // Files from the Finder go to the library, wherever they land. Caption files become captions.
    DropArea {
        id: drop

        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: event => {
            const isCaptions = url => /\.(srt|vtt)$/i.test(url.toString());
            const captions = event.urls.filter(isCaptions);
            const media = event.urls.filter(url => !isCaptions(url));
            if (media.length > 0)
                editor.session.library.addFiles(media);
            if (captions.length > 0)
                editor.addCaptions(captions[0]);
        }

        Rectangle {
            anchors.fill: parent
            visible: drop.containsDrag
            color: "#1affffff"
            border.width: 2
            border.color: Theme.primary

            Text {
                anchors.centerIn: parent
                text: qsTr("Add to the project")
                color: Theme.text
                font.pixelSize: 18
            }
        }
    }
}
