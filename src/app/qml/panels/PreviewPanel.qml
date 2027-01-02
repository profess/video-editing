import QtQuick
import QtQuick.Layouts

// The picture at the playhead, and the buttons for playing.
Item {
    id: panel

    required property EditorSession session

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            id: stage

            readonly property double aspect: panel.session.canvasWidth / panel.session.canvasHeight

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12

            PreviewItem {
                id: view

                anchors.centerIn: parent
                width: Math.floor(Math.min(stage.width, stage.height * stage.aspect))
                height: Math.floor(width / stage.aspect)
                Component.onCompleted: panel.session.playback.setView(view)
            }

            MaskOutline {
                anchors.fill: view
                session: panel.session
            }
        }

        Caption {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.bottomMargin: 4
            horizontalAlignment: Text.AlignHCenter
            text: (panel.session.proposed ? qsTr("Proposed (not saved)") + "   " : "") + panel.session.playback.note
            color: panel.session.proposed ? Theme.proposal : Theme.warning
        }

        Divider {}

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: 42
            spacing: 4

            AppButton {
                iconName: "skip-back"
                tip: qsTr("Go to start (Home)")
                onClicked: panel.session.playback.seek(0)
            }

            AppButton {
                iconName: "step-back"
                tip: qsTr("Previous frame (←)")
                onClicked: panel.session.playback.step(-1)
            }

            AppButton {
                iconName: panel.session.playback.playing ? "pause" : "play"
                tip: panel.session.playback.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
                primary: true
                enabled: panel.session.durationMs > 0
                onClicked: panel.session.playback.togglePlaying()
            }

            AppButton {
                iconName: "step-forward"
                tip: qsTr("Next frame (→)")
                onClicked: panel.session.playback.step(1)
            }

            AppButton {
                iconName: "skip-forward"
                tip: qsTr("Go to end (End)")
                onClicked: panel.session.playback.seek(panel.session.durationMs)
            }

            Text {
                Layout.leftMargin: 10
                text: panel.session.formatTime(panel.session.playback.playheadMs) + " / " + panel.session.formatTime(panel.session.durationMs)
                color: Theme.muted
                font.family: "Menlo"
                font.pixelSize: Theme.normal
            }
        }
    }
}
