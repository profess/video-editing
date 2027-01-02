pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// Brings the whole video to a loudness, as one step to undo.
AppDialog {
    id: dialog

    required property EditorSession session
    property int target: -14
    /// As `loudness()` of the session gives it. Worked out only while the dialog is open.
    property var now: ({})

    objectName: "loudnessDialog"
    title: qsTr("Loudness")
    width: 440
    onAboutToShow: now = session.loudness()

    Connections {
        target: dialog.session
        enabled: dialog.visible

        function onDocumentChanged() {
            dialog.now = dialog.session.loudness();
        }
    }

    contentItem: ColumnLayout {
        spacing: 14

        Text {
            objectName: "loudnessNow"
            Layout.fillWidth: true
            text: dialog.now.known ? qsTr("The video has about %1 LUFS now.").arg(Qt.locale().toString(dialog.now.lufs, "f", 1)) : (dialog.now.why ?? "")
            color: dialog.now.known ? Theme.text : Theme.warning
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }

        Segmented {
            value: dialog.target
            options: [
                {
                    value: -14,
                    label: qsTr("Internet (-14)")
                },
                {
                    value: -16,
                    label: qsTr("Podcast (-16)")
                },
                {
                    value: -23,
                    label: qsTr("Television (-23)")
                }
            ]
            onChosen: value => dialog.target = value
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("This is an estimate: effects and tracks that get quieter while others are heard don't count. Later edits don't keep the loudness, so set it last.")
            color: Theme.muted
            font.pixelSize: Theme.normal
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8

            AppButton {
                text: qsTr("Close")
                outlined: true
                onClicked: dialog.close()
            }

            AppButton {
                objectName: "applyLoudness"
                text: qsTr("Apply")
                primary: true
                enabled: (dialog.now.known ?? false) && !dialog.session.proposed
                onClicked: {
                    dialog.session.setLoudness(dialog.target);
                    dialog.close();
                }
            }
        }
    }
}
