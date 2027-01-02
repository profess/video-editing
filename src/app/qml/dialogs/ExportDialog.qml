import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Progress goes on while the dialog is closed.
AppDialog {
    id: dialog

    property alias session: exporter.session
    property alias maker: exporter.maker
    property bool reviewing: false
    readonly property bool running: exporter.state === "running"
    readonly property bool waiting: exporter.state === "waiting"
    readonly property alias progress: exporter.progress

    function begin() {
        open();
        if (!running && !waiting && exporter.blocker === "")
            chooser.open();
    }

    title: qsTr("Export video")
    width: 420

    ExportController {
        id: exporter
    }

    contentItem: ColumnLayout {
        spacing: 12

        Text {
            Layout.fillWidth: true
            visible: dialog.session !== null
            text: dialog.session ? qsTr("%1×%2 · %3 fps · %4 · MP4 (H.264)").arg(dialog.session.canvasWidth).arg(dialog.session.canvasHeight).arg(dialog.session.fps).arg(dialog.session.formatShort(dialog.session.durationMs)) : ""
            color: Theme.muted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }

        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: {
                if (dialog.waiting)
                    return qsTr("%1 The export starts by itself, with the project as it was when you clicked.").arg(exporter.preparing);
                if (exporter.state === "failed")
                    return exporter.canUseOriginal ? exporter.error : qsTr("Export failed: %1").arg(exporter.error);
                if (exporter.blocker !== "" && !dialog.running)
                    return exporter.blocker;
                if (exporter.state === "done")
                    return qsTr("Saved as %1").arg(decodeURIComponent(exporter.file.toString().split("/").pop()));
                if (exporter.preparing !== "")
                    return exporter.preparing;
                return dialog.reviewing ? qsTr("Exports the saved project, not the agent's proposal.") : "";
            }
            color: exporter.state === "failed" ? Theme.destructive : exporter.state === "done" ? Theme.ready : Theme.warning
            font.pixelSize: 13
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }

        ProgressBar {
            Layout.fillWidth: true
            visible: dialog.running
            value: exporter.progress
            palette.dark: Theme.primary
            palette.midlight: Theme.input
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 8
            spacing: 8

            AppButton {
                text: dialog.waiting ? qsTr("Cancel") : qsTr("Cancel export")
                outlined: true
                visible: dialog.running || dialog.waiting
                onClicked: exporter.cancel()
            }

            AppButton {
                text: qsTr("Select these clips")
                outlined: true
                visible: exporter.canSelectBlocking && !dialog.running && !dialog.waiting
                onClicked: {
                    exporter.selectBlocking();
                    dialog.close();
                }
            }

            AppButton {
                text: qsTr("Export with the original")
                outlined: true
                visible: exporter.canUseOriginal
                onClicked: exporter.exportWithOriginal()
            }

            AppButton {
                text: qsTr("Show in Finder")
                outlined: true
                visible: exporter.state === "done"
                onClicked: exporter.showInFinder()
            }

            AppButton {
                text: dialog.running || dialog.waiting ? qsTr("Hide") : qsTr("Close")
                outlined: true
                onClicked: dialog.close()
            }

            AppButton {
                text: qsTr("Export…")
                primary: true
                visible: !dialog.running && !dialog.waiting
                enabled: exporter.blocker === ""
                onClicked: chooser.open()
            }
        }
    }

    FileDialog {
        id: chooser

        title: qsTr("Export video")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "mp4"
        nameFilters: ["MP4 (*.mp4)"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.MoviesLocation)
        selectedFile: dialog.session ? currentFolder + "/" + encodeURIComponent(dialog.session.title) + ".mp4" : ""
        onAccepted: exporter.start(selectedFile)
    }
}
