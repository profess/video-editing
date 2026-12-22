import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Editor

ApplicationWindow {
    id: window

    function clock(ms) {
        const seconds = Math.floor(ms / 1000);
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0") + "." + String(ms % 1000).padStart(3, "0");
    }

    property alias controller: controller

    width: 1280
    height: 800
    visible: true
    color: "#18181b"
    title: controller.title || "Playback test"

    PlayerController {
        id: controller

        view: video
    }

    FileDialog {
        id: dialog

        nameFilters: ["Videos (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.ts)", "All files (*)"]
        onAccepted: controller.open(selectedFile)
    }

    Shortcut {
        sequence: "Space"
        onActivated: controller.toggle()
    }

    Shortcut {
        sequence: "Left"
        onActivated: controller.step(-1)
    }

    Shortcut {
        sequence: "Right"
        onActivated: controller.step(1)
    }

    Shortcut {
        sequences: [StandardKey.Open]
        onActivated: dialog.open()
    }

    DropArea {
        anchors.fill: parent
        onDropped: drop => {
            if (drop.hasUrls)
                controller.open(drop.urls[0]);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            id: stage

            Layout.fillWidth: true
            Layout.fillHeight: true

            VideoItem {
                id: video

                anchors.centerIn: parent
                width: Math.min(stage.width, stage.height * controller.aspect)
                height: width / controller.aspect
            }

            Label {
                anchors.centerIn: parent
                visible: controller.error !== "" || controller.title === ""
                text: controller.error || "Drop a video here, or press ⌘O"
                color: "#a1a1aa"
                font.pixelSize: 16
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 12

            Button {
                text: "Open…"
                focusPolicy: Qt.NoFocus
                onClicked: dialog.open()
            }

            Button {
                text: controller.playing ? "Pause" : "Play"
                enabled: controller.title !== ""
                focusPolicy: Qt.NoFocus
                onClicked: controller.toggle()
            }

            Label {
                text: window.clock(controller.positionMs)
                color: "#e4e4e7"
                font.family: "Menlo"
            }

            Slider {
                id: scrub

                Layout.fillWidth: true
                enabled: controller.title !== ""
                focusPolicy: Qt.NoFocus
                to: Math.max(1, controller.durationMs)
                onMoved: controller.seek(Math.round(value))

                Binding on value {
                    value: controller.positionMs
                    when: !scrub.pressed
                }
            }

            Label {
                text: window.clock(controller.durationMs)
                color: "#a1a1aa"
                font.family: "Menlo"
            }
        }
    }
}
