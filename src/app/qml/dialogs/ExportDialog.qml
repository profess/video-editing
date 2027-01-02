pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// What to export, and how far it is. Progress goes on while the dialog is closed.
AppDialog {
    id: dialog

    property alias session: exporter.session
    property alias maker: exporter.maker
    property bool reviewing: false
    readonly property bool running: exporter.state === "running"
    readonly property bool waiting: exporter.state === "waiting"
    readonly property alias progress: exporter.progress
    readonly property alias controller: exporter

    /// As `ExportController.start` takes them, without the range and the captions' track.
    property var chosen: ({})
    property string preset: "internet"
    property bool more: false
    property bool wholeProject: true
    property double from: 0
    property double to: 0
    property string captionTrack
    /// Counts up when the saved project changes, because `describe` doesn't say so itself.
    property int revision: 0

    readonly property bool isMovie: chosen.kind === "movie"
    readonly property bool isSound: chosen.kind === "sound"
    readonly property bool hasCaptions: (chosen.captions ?? "none") !== "none"
    readonly property var options: {
        const all = Object.assign({}, chosen);
        if (!wholeProject) {
            all.range_start_ms = from;
            all.range_end_ms = to;
        }
        if (hasCaptions)
            all.caption_track = captionTrack;
        return all;
    }
    readonly property var facts: {
        revision;
        return visible ? exporter.describe(options) : ({});
    }

    readonly property var presets: ({
            internet: {
                kind: "movie",
                codec: "h264",
                quality: "normal",
                short_side: 0
            },
            small: {
                kind: "movie",
                codec: "h264",
                quality: "small",
                short_side: 720
            },
            hevc: {
                kind: "movie",
                codec: "hevc",
                quality: "normal",
                short_side: 0
            },
            prores: {
                kind: "movie",
                codec: "prores",
                quality: "normal",
                short_side: 0
            },
            sound: {
                kind: "sound",
                sound: "m4a"
            },
            gif: {
                kind: "gif",
                short_side: 360
            }
        })

    function begin() {
        if (!running && !waiting) {
            const last = exporter.lastOptions();
            // The preset the last options began with; they may have been changed since.
            preset = last.kind === "sound" || last.kind === "gif" ? last.kind : last.codec === "hevc" || last.codec === "prores" ? last.codec : last.quality === "small" ? "small" : "internet";
            chosen = last.kind ? last : presets[preset];
            const item = session.selection;
            wholeProject = true;
            from = item.startMs ?? 0;
            to = item.endMs ?? session.durationMs;
            captionTrack = exporter.captionTracks[0]?.value ?? "";
            if (captionTrack === "" && hasCaptions)
                change({
                    captions: "none",
                    hide_caption_track: false
                });
            limitSize();
        }
        open();
    }

    function change(values) {
        chosen = Object.assign({}, chosen, values);
        // Another codec can refuse the size.
        limitSize();
    }

    function usePreset(name) {
        preset = name;
        const keepsCaptions = presets[name].kind !== "gif" && !(chosen.captions === "in_file" && (name === "prores" || name === "sound"));
        chosen = Object.assign({
            captions: keepsCaptions ? chosen.captions ?? "none" : "none",
            hide_caption_track: keepsCaptions && (chosen.hide_caption_track ?? false)
        }, presets[name]);
        limitSize();
    }

    /// A GIF isn't made larger than the project, and no size is offered that can't be made.
    function limitSize() {
        if (!session || chosen.kind === "sound")
            return;
        const wanted = chosen.short_side ?? 0;
        const whole = exporter.describe({
            kind: chosen.kind,
            codec: chosen.codec
        });
        const sizes = whole.sizes ?? [];
        const tooLarge = chosen.kind === "gif" && wanted >= Math.min(whole.width, whole.height);
        if (!tooLarge && sizes.some(size => size.value === wanted))
            return;
        const usual = tooLarge || sizes.length === 0 || sizes[0].value === 0 ? 0 : sizes[0].value;
        if (usual !== wanted)
            chosen = Object.assign({}, chosen, {
                short_side: usual
            });
    }

    function useCaptions(how) {
        const track = exporter.captionTracks.find(entry => entry.value === captionTrack);
        change({
            captions: how,
            hide_caption_track: how !== "none" && (track?.captions ?? false)
        });
    }

    /// Of the saved project at the playhead. The user gets a message when it is there.
    function savePicture(file) {
        exporter.start(file, {
            kind: "picture",
            range_start_ms: session.playback.playheadMs
        });
    }

    function save(file) {
        if (exporter.describe(options, file).caption_file_exists) {
            replaceCaptions.file = file;
            replaceCaptions.open();
        } else {
            exporter.start(file, options);
        }
    }

    title: qsTr("Export")
    width: 460

    ExportController {
        id: exporter

        onBlockerChanged: dialog.revision++
    }

    component Field: RowLayout {
        property alias label: name.text

        Layout.fillWidth: true
        spacing: 12

        Caption {
            id: name

            Layout.preferredWidth: 90
            color: Theme.text
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        Text {
            objectName: "exportFacts"
            Layout.fillWidth: true
            text: {
                const facts = dialog.facts;
                if (!facts.extension)
                    return "";
                const parts = dialog.isSound ? [] : [qsTr("%1 × %2").arg(facts.width).arg(facts.height), qsTr("%1 fps").arg(dialog.chosen.kind === "gif" ? Math.min(facts.fps, 15) : facts.fps)];
                parts.push(dialog.session.formatShort(facts.duration_ms));
                const names = {
                    h264: qsTr("MP4 (H.264)"),
                    hevc: qsTr("MP4 (HEVC)"),
                    prores: qsTr("MOV (ProRes 422 HQ)"),
                    m4a: qsTr("M4A (AAC)"),
                    wav: qsTr("WAV (24 bits)"),
                    gif: qsTr("GIF")
                };
                parts.push(names[dialog.isMovie ? dialog.chosen.codec : facts.extension]);
                return parts.join(" · ");
            }
            color: Theme.muted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: !dialog.running
            spacing: 10

            Field {
                label: qsTr("Format")

                AppComboBox {
                    objectName: "exportFormat"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Format")
                    current: dialog.preset
                    options: [["internet", qsTr("Video for the internet")], ["small", qsTr("Small video")], ["hevc", qsTr("HEVC video")], ["prores", qsTr("For further editing (ProRes)")], ["sound", qsTr("Only sound")], ["gif", qsTr("GIF")]].map(entry => ({
                                value: entry[0],
                                label: entry[1]
                            }))
                    onChosen: value => dialog.usePreset(value)
                }
            }

            Field {
                visible: dialog.isSound
                label: qsTr("Sound")

                Segmented {
                    objectName: "exportSound"
                    value: dialog.chosen.sound ?? "m4a"
                    options: [
                        {
                            value: "m4a",
                            label: "M4A"
                        },
                        {
                            value: "wav",
                            label: "WAV"
                        }
                    ]
                    onChosen: value => dialog.change({
                            sound: value
                        })
                }
            }

            AppButton {
                objectName: "exportMore"
                text: dialog.more ? qsTr("Less") : qsTr("More")
                iconName: dialog.more ? "chevron-up" : "chevron-down"
                onClicked: dialog.more = !dialog.more
            }

            Field {
                visible: dialog.more && !dialog.isSound
                label: qsTr("Size")

                AppComboBox {
                    id: sizes

                    objectName: "exportSize"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Size")
                    current: dialog.chosen.short_side ?? 0
                    options: dialog.facts.sizes ?? []
                    onOptionsChanged: show()
                    onChosen: value => dialog.change({
                            short_side: value
                        })
                }
            }

            Field {
                visible: dialog.more && dialog.isMovie && dialog.chosen.codec !== "prores"
                label: qsTr("Quality")

                Segmented {
                    objectName: "exportQuality"
                    value: dialog.chosen.quality ?? "normal"
                    options: [["small", qsTr("Small file")], ["normal", qsTr("Normal")], ["high", qsTr("High")]].map(entry => ({
                                value: entry[0],
                                label: entry[1]
                            }))
                    onChosen: value => dialog.change({
                            quality: value
                        })
                }
            }

            Field {
                visible: dialog.more
                label: qsTr("Part")

                Segmented {
                    objectName: "exportPart"
                    value: dialog.wholeProject
                    options: [
                        {
                            value: true,
                            label: qsTr("Everything")
                        },
                        {
                            value: false,
                            label: qsTr("From … to …")
                        }
                    ]
                    onChosen: value => dialog.wholeProject = value
                }
            }

            RowLayout {
                visible: dialog.more && !dialog.wholeProject && dialog.session !== null
                Layout.leftMargin: 102
                spacing: 12
                uniformCellSizes: true

                Loader {
                    Layout.fillWidth: true
                    active: dialog.session !== null
                    sourceComponent: TimeField {
                        session: dialog.session
                        label: qsTr("From")
                        value: dialog.from
                        onCommitted: ms => dialog.from = ms
                    }
                }

                Loader {
                    Layout.fillWidth: true
                    active: dialog.session !== null
                    sourceComponent: TimeField {
                        session: dialog.session
                        label: qsTr("To")
                        value: dialog.to
                        onCommitted: ms => dialog.to = ms
                    }
                }
            }

            Field {
                visible: dialog.more && dialog.chosen.kind !== "gif" && exporter.captionTracks.length > 0
                label: qsTr("Captions")

                AppComboBox {
                    objectName: "exportCaptions"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Captions")
                    current: dialog.chosen.captions ?? "none"
                    options: [
                        {
                            value: "none",
                            label: qsTr("No extra captions")
                        },
                        {
                            value: "srt",
                            label: qsTr("SRT file beside it")
                        },
                        {
                            value: "vtt",
                            label: qsTr("VTT file beside it")
                        }
                    ].concat(dialog.isMovie && dialog.chosen.codec !== "prores" ? [
                        {
                            value: "in_file",
                            label: qsTr("In the video, to switch on")
                        }
                    ] : [])
                    onOptionsChanged: show()
                    onChosen: value => dialog.useCaptions(value)
                }
            }

            Field {
                visible: dialog.more && dialog.hasCaptions && exporter.captionTracks.length > 1
                label: qsTr("Track")

                AppComboBox {
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Caption track")
                    current: dialog.captionTrack
                    options: exporter.captionTracks
                    onChosen: value => {
                        dialog.captionTrack = value;
                        dialog.useCaptions(dialog.chosen.captions);
                    }
                }
            }

            RowLayout {
                visible: dialog.more && dialog.hasCaptions && dialog.isMovie

                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Show them in the picture too")
                    color: Theme.text
                }

                AppSwitch {
                    objectName: "exportShowCaptions"
                    checked: !(dialog.chosen.hide_caption_track ?? false)
                    Accessible.name: qsTr("Show them in the picture too")
                    onToggled: {
                        dialog.change({
                            hide_caption_track: !checked
                        });
                        checked = Qt.binding(() => !(dialog.chosen.hide_caption_track ?? false));
                    }
                }
            }
        }

        Text {
            objectName: "exportMessage"
            Layout.fillWidth: true
            visible: text !== ""
            text: {
                if (dialog.waiting)
                    return qsTr("%1 The export starts by itself, with the project as it was when you clicked.").arg(exporter.preparing);
                if (exporter.canUseOriginal || (exporter.state === "failed" && exporter.canSelectBlocking && exporter.blocker === ""))
                    return exporter.error;
                if (dialog.running)
                    return dialog.reviewing ? qsTr("Exports the saved project, not the agent's proposal.") : "";
                if (exporter.blocker !== "")
                    return exporter.blocker;
                if (dialog.facts.problem)
                    return dialog.facts.problem;
                if (exporter.state === "failed")
                    return qsTr("Export failed: %1").arg(exporter.error);
                if (exporter.state === "done")
                    return qsTr("Saved as %1").arg(decodeURIComponent(exporter.file.toString().split("/").pop()));
                if (exporter.preparing !== "")
                    return exporter.preparing;
                return dialog.reviewing ? qsTr("Exports the saved project, not the agent's proposal.") : "";
            }
            color: dialog.running || exporter.blocker !== "" || dialog.facts.problem ? Theme.warning : exporter.state === "failed" ? Theme.destructive : exporter.state === "done" ? Theme.ready : Theme.warning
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
                objectName: "exportStart"
                text: qsTr("Export…")
                primary: true
                visible: !dialog.running && !dialog.waiting
                enabled: exporter.blocker === "" && !dialog.facts.problem
                onClicked: chooser.open()
            }
        }
    }

    ConfirmDialog {
        id: replaceCaptions

        property url file

        title: qsTr("Replace the caption file?")
        text: qsTr("There is a caption file with this name beside the video already. It may have been corrected by hand.")
        action: qsTr("Replace")
        onAccepted: exporter.start(file, dialog.options)
    }

    FileDialog {
        id: chooser

        readonly property string extension: dialog.facts.extension ?? "mp4"

        title: qsTr("Export")
        fileMode: FileDialog.SaveFile
        defaultSuffix: extension
        nameFilters: [extension.toUpperCase() + " (*." + extension + ")"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.MoviesLocation)
        selectedFile: dialog.session ? currentFolder + "/" + encodeURIComponent(dialog.session.title) + "." + extension : ""
        onAccepted: dialog.save(selectedFile)
    }
}
