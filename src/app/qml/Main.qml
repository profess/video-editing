pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs

ApplicationWindow {
    id: window

    required property AppController app
    readonly property EditorSession session: app.session
    readonly property EditorView editor: loader.item as EditorView
    /// Keys without ⌘ belong to a text field while one has the focus.
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.cursorPosition !== undefined
    readonly property bool canEdit: session !== null && !session.proposed
    readonly property bool isVertical: session !== null && session.canvasHeight > session.canvasWidth
    /// Which commands are possible now.
    readonly property var can: session?.can ?? ({})

    width: 1440
    height: 900
    minimumWidth: 960
    minimumHeight: 600
    visible: true
    color: Theme.background
    title: session ? session.title : Qt.application.displayName

    palette.window: Theme.background
    palette.windowText: Theme.text
    palette.text: Theme.text
    palette.placeholderText: Theme.faint
    palette.highlight: "#3f3f7a"
    palette.highlightedText: Theme.text
    palette.toolTipBase: Theme.popover
    palette.toolTipText: Theme.text
    palette.mid: Theme.input
    palette.dark: Theme.faint

    /// Does something that closes the project, but asks first if that would stop an export.
    function leave(action) {
        if (editor?.exporter.running) {
            stopExport.next = action;
            stopExport.open();
        } else {
            action();
        }
    }

    onClosing: close => {
        if (editor?.exporter.running) {
            close.accepted = false;
            leave(() => Qt.quit());
        }
    }

    // Files may have been moved while another app was in front.
    onActiveChanged: if (active && session)
        session.library.checkMedia()

    Settings {
        property alias x: window.x
        property alias y: window.y
        property alias width: window.width
        property alias height: window.height

        category: "window"
    }

    menuBar: MenuBar {
        Menu {
            title: qsTr("File")

            Action {
                text: qsTr("New Project…")
                shortcut: StandardKey.New
                onTriggered: newProject.open()
            }

            Action {
                text: qsTr("Open…")
                shortcut: StandardKey.Open
                onTriggered: openDialog.open()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Add Media…")
                shortcut: "Ctrl+I"
                enabled: window.session !== null
                onTriggered: window.editor.library.picker.open()
            }

            Action {
                text: qsTr("Loudness…")
                enabled: window.canEdit
                onTriggered: window.editor.loudness.open()
            }

            Action {
                text: qsTr("Export…")
                shortcut: "Ctrl+E"
                enabled: window.session !== null
                onTriggered: window.editor.exporter.begin()
            }

            Action {
                text: qsTr("Save Picture…")
                enabled: window.session !== null && !(window.editor?.exporter.running ?? false) && window.session.durationMs > 0
                onTriggered: pictureDialog.open()
            }

            Action {
                text: qsTr("Add Captions From a File…")
                enabled: window.canEdit
                onTriggered: captionsDialog.open()
            }

            Action {
                text: qsTr("Duplicate Project…")
                shortcut: "Ctrl+Shift+S"
                enabled: window.session !== null
                onTriggered: duplicateDialog.open()
            }

            Action {
                text: window.isVertical ? qsTr("Make a Wide Copy…") : qsTr("Make a Vertical Copy…")
                enabled: window.canEdit
                onTriggered: resizedDialog.open()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Close Project")
                shortcut: "Ctrl+Shift+W"
                enabled: window.session !== null
                onTriggered: window.leave(() => window.app.closeProject())
            }

            MenuSeparator {}

            Action {
                text: qsTr("Settings…")
                shortcut: StandardKey.Preferences
                onTriggered: settings.open()
            }
        }

        Menu {
            title: qsTr("Edit")

            Action {
                text: qsTr("Undo")
                shortcut: StandardKey.Undo
                enabled: window.typing || (window.session?.canUndo ?? false)
                onTriggered: window.typing ? window.activeFocusItem.undo() : window.session.undo()
            }

            Action {
                text: qsTr("Redo")
                shortcut: StandardKey.Redo
                enabled: window.typing || (window.session?.canRedo ?? false)
                onTriggered: window.typing ? window.activeFocusItem.redo() : window.session.redo()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Copy")
                shortcut: StandardKey.Copy
                enabled: window.typing || (window.canEdit && (window.session?.selectedId ?? "") !== "")
                onTriggered: window.typing ? window.activeFocusItem.copy() : window.session.copy()
            }

            Action {
                text: qsTr("Paste")
                shortcut: StandardKey.Paste
                enabled: window.typing || (window.can.paste ?? false)
                onTriggered: window.typing ? window.activeFocusItem.paste() : window.session.paste()
            }

            Action {
                text: qsTr("Paste Properties")
                shortcut: "Ctrl+Alt+V"
                enabled: !window.typing && (window.can.pasteProperties ?? false)
                onTriggered: window.session.pasteProperties()
            }

            Action {
                text: qsTr("Duplicate")
                shortcut: "Ctrl+D"
                enabled: !window.typing && (window.can.duplicate ?? false)
                onTriggered: window.session.duplicate()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Delete")
                enabled: window.canEdit && window.session.selectedId !== ""
                onTriggered: window.session.deleteSelection(false)
            }

            Action {
                text: qsTr("Ripple Delete")
                enabled: window.can.rippleDelete ?? false
                onTriggered: window.session.deleteSelection(true)
            }
        }

        Menu {
            title: qsTr("Clip")

            Action {
                text: qsTr("Split at Playhead")
                enabled: window.canEdit
                onTriggered: window.session.split()
            }

            Action {
                text: qsTr("Split All Tracks at Playhead")
                enabled: window.can.splitAll ?? false
                onTriggered: window.session.splitAllTracks()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Trim Start to Playhead")
                enabled: window.can.trim ?? false
                onTriggered: window.session.trimToPlayhead(true)
            }

            Action {
                text: qsTr("Trim End to Playhead")
                enabled: window.can.trim ?? false
                onTriggered: window.session.trimToPlayhead(false)
            }

            Action {
                text: qsTr("Extend to Playhead")
                enabled: window.can.extend ?? false
                onTriggered: window.session.extendToPlayhead()
            }

            Action {
                text: qsTr("Roll Nearest Cut to Playhead")
                enabled: window.can.roll ?? false
                onTriggered: window.session.rollToPlayhead()
            }

            Action {
                text: qsTr("Slip One Frame Earlier")
                enabled: window.can.clip ?? false
                onTriggered: window.session.slip(-1)
            }

            Action {
                text: qsTr("Slip One Frame Later")
                enabled: window.can.clip ?? false
                onTriggered: window.session.slip(1)
            }

            Action {
                text: qsTr("Slide One Frame Earlier")
                enabled: window.can.clip ?? false
                onTriggered: window.session.slide(-1)
            }

            Action {
                text: qsTr("Slide One Frame Later")
                enabled: window.can.clip ?? false
                onTriggered: window.session.slide(1)
            }

            MenuSeparator {}

            Action {
                text: qsTr("Replace With…")
                enabled: window.can.clip ?? false
                onTriggered: replaceMenu.popup()
            }

            Action {
                text: qsTr("Join With the One Before")
                enabled: window.can.join ?? false
                onTriggered: window.session.joinItems()
            }

            Action {
                text: qsTr("Close Gaps on This Track")
                enabled: window.can.clip ?? false
                onTriggered: window.session.closeGaps()
            }

            Action {
                text: window.session?.selection.disabled ? qsTr("Switch On") : qsTr("Switch Off")
                enabled: window.can.clip ?? false
                onTriggered: window.session.toggleDisabled()
            }

            Action {
                text: qsTr("Match Loudness")
                enabled: window.canEdit
                onTriggered: window.session.matchLoudness()
            }

            Action {
                text: qsTr("Blur Faces")
                enabled: window.canEdit
                onTriggered: window.session.blurFaces()
            }

            Action {
                text: qsTr("Follow the Face")
                enabled: window.canEdit
                onTriggered: window.session.followFace()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Add Text at Playhead")
                enabled: window.canEdit
                onTriggered: window.session.addText()
            }

            Action {
                text: qsTr("Captions…")
                enabled: window.can.captions ?? false
                onTriggered: window.editor.timeline.showCaptions()
            }

            MenuSeparator {}

            Action {
                text: qsTr("Add Video Track")
                enabled: window.canEdit
                onTriggered: window.session.addTrack("video")
            }

            Action {
                text: qsTr("Add Audio Track")
                enabled: window.canEdit
                onTriggered: window.session.addTrack("audio")
            }

            Action {
                text: qsTr("Add Overlay Track")
                enabled: window.canEdit
                onTriggered: window.session.addTrack("overlay")
            }
        }

        Menu {
            title: qsTr("Playback")

            Action {
                text: window.session?.playback.playing ? qsTr("Pause") : qsTr("Play")
                enabled: (window.session?.durationMs ?? 0) > 0
                onTriggered: window.session.playback.togglePlaying()
            }

            Action {
                text: qsTr("Go to Start")
                enabled: window.session !== null
                onTriggered: window.session.playback.seek(0)
            }

            Action {
                text: qsTr("Go to End")
                enabled: window.session !== null
                onTriggered: window.session.playback.seek(window.session.durationMs)
            }
        }

        Menu {
            title: qsTr("View")

            Action {
                text: qsTr("Zoom Timeline In")
                shortcut: StandardKey.ZoomIn
                enabled: window.session !== null
                onTriggered: window.editor.timeline.zoom(1.5)
            }

            Action {
                text: qsTr("Zoom Timeline Out")
                shortcut: StandardKey.ZoomOut
                enabled: window.session !== null
                onTriggered: window.editor.timeline.zoom(1 / 1.5)
            }

            Action {
                text: qsTr("Inspector")
                shortcut: "Ctrl+1"
                enabled: window.session !== null
                onTriggered: window.editor.showTab(0)
            }

            Action {
                text: qsTr("Agent")
                shortcut: "Ctrl+2"
                enabled: window.session !== null
                onTriggered: window.editor.showTab(1)
            }

            Action {
                text: qsTr("Edit History")
                enabled: window.session !== null
                onTriggered: window.editor.showHistory()
            }
        }

        Menu {
            title: qsTr("Help")

            Action {
                text: qsTr("Keyboard Shortcuts")
                onTriggered: shortcuts.open()
            }
        }
    }

    component Key: Shortcut {
        enabled: window.session !== null && !window.typing
    }

    Key {
        sequence: "Space"
        onActivated: window.session.playback.togglePlaying()
    }

    Key {
        sequence: "Left"
        onActivated: window.session.playback.step(-1)
    }

    Key {
        sequence: "Right"
        onActivated: window.session.playback.step(1)
    }

    Key {
        sequence: "Home"
        onActivated: window.session.playback.seek(0)
    }

    Key {
        sequence: "End"
        onActivated: window.session.playback.seek(window.session.durationMs)
    }

    Key {
        sequence: "S"
        onActivated: window.session.split()
    }

    Key {
        sequence: "T"
        onActivated: if (window.canEdit)
            window.session.addText()
    }

    Key {
        sequences: ["Delete", "Backspace"]
        onActivated: window.session.deleteSelection(false)
    }

    Key {
        sequences: ["Shift+Delete", "Shift+Backspace"]
        onActivated: window.session.deleteSelection(true)
    }

    /// Keys that edit are off while a proposal is shown.
    component EditKey: Key {
        enabled: window.canEdit && !window.typing
    }

    EditKey {
        sequence: "Q"
        onActivated: window.session.trimToPlayhead(true)
    }

    EditKey {
        sequence: "W"
        onActivated: window.session.trimToPlayhead(false)
    }

    EditKey {
        sequence: "E"
        onActivated: window.session.extendToPlayhead()
    }

    EditKey {
        sequence: "R"
        onActivated: window.session.rollToPlayhead()
    }

    EditKey {
        sequence: "D"
        onActivated: window.session.toggleDisabled()
    }

    EditKey {
        sequence: "Shift+S"
        onActivated: window.session.splitAllTracks()
    }

    EditKey {
        sequence: "Alt+Left"
        onActivated: window.session.slip(-1)
    }

    EditKey {
        sequence: "Alt+Right"
        onActivated: window.session.slip(1)
    }

    EditKey {
        sequence: "Shift+Alt+Left"
        onActivated: window.session.slip(-10)
    }

    EditKey {
        sequence: "Shift+Alt+Right"
        onActivated: window.session.slip(10)
    }

    EditKey {
        sequence: "Meta+Alt+Left"
        onActivated: window.session.slide(-1)
    }

    EditKey {
        sequence: "Meta+Alt+Right"
        onActivated: window.session.slide(1)
    }

    Key {
        sequence: "Escape"
        onActivated: {
            if (window.editor.timeline.dragging)
                window.editor.timeline.controller.cancel();
            else
                window.session.select("");
        }
    }

    Shortcut {
        sequence: "?"
        enabled: !window.typing
        onActivated: shortcuts.open()
    }

    Loader {
        id: loader

        anchors.fill: parent
        sourceComponent: window.session ? editorView : startView
    }

    Component {
        id: startView

        StartWindow {
            app: window.app
            onCreateRequested: newProject.open()
            onOpenRequested: openDialog.open()
        }
    }

    Component {
        id: editorView

        EditorView {
            session: window.session
            agent: window.app.agent
            indexer: window.app.indexer
            maker: window.app.maker
            speech: window.app.speech
            onSettingsRequested: settings.open()
            onCloseRequested: window.leave(() => window.app.closeProject())
            onShortcutsRequested: shortcuts.open()
        }
    }

    // Another project while one is open: the views belong to one project, so they are made anew.
    Connections {
        target: window.app

        function onSessionChanged() {
            loader.active = false;
            loader.active = true;
        }

        function onMessage(text) {
            toast.show(text);
        }
    }

    Connections {
        target: window.session

        function onMessage(text) {
            toast.show(text);
        }
    }

    Toast {
        id: toast

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
    }

    ConfirmDialog {
        id: stopExport

        property var next: null

        title: qsTr("Stop the export?")
        text: qsTr("The video is not finished yet.")
        action: qsTr("Stop export")
        onAccepted: next()
    }

    // The files that can take the place of the selected clip's.
    AppMenu {
        id: replaceMenu

        objectName: "replaceMenu"
        height: Math.min(implicitHeight, window.height - 40)

        Instantiator {
            model: window.session?.library.media ?? null
            onObjectAdded: (index, item) => replaceMenu.insertAction(index, item)
            onObjectRemoved: (index, item) => replaceMenu.removeAction(item)

            delegate: Action {
                required property string assetId
                required property string name
                required property bool hasVideo
                required property bool silent

                text: name
                enabled: window.session?.selection.trackKind === "audio" ? !silent : hasVideo
                onTriggered: window.session.replaceClip(assetId)
            }
        }
    }

    ShortcutsDialog {
        id: shortcuts
    }

    SettingsDialog {
        id: settings

        settings: window.app.settings
        speech: window.app.speech
        madeFiles: window.app.madeFiles
    }

    NewProjectDialog {
        id: newProject

        onAccepted: createDialog.open()
    }

    component ProjectDialog: FileDialog {
        nameFilters: [qsTr("Video projects") + " (*." + window.app.projectExtension + ")"]
    }

    ProjectDialog {
        id: createDialog

        title: qsTr("New project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: window.app.projectExtension
        currentFolder: StandardPaths.writableLocation(StandardPaths.MoviesLocation)
        onAccepted: window.leave(() => window.app.create(selectedFile, newProject.size.width, newProject.size.height, newProject.fps))
    }

    ProjectDialog {
        id: openDialog

        title: qsTr("Open project")
        onAccepted: window.leave(() => window.app.open(selectedFile))
    }

    ProjectDialog {
        id: duplicateDialog

        title: qsTr("Duplicate project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: window.app.projectExtension
        onAccepted: window.app.duplicate(selectedFile)
    }

    ProjectDialog {
        id: resizedDialog

        title: window.isVertical ? qsTr("Make a wide copy") : qsTr("Make a vertical copy")
        fileMode: FileDialog.SaveFile
        defaultSuffix: window.app.projectExtension
        onAccepted: {
            const size = window.isVertical ? [1920, 1080] : [1080, 1920];
            window.leave(() => window.app.duplicateResized(selectedFile, size[0], size[1]));
        }
    }

    FileDialog {
        id: pictureDialog

        title: qsTr("Save the picture at the playhead")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: ["PNG (*.png)"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.PicturesLocation)
        selectedFile: window.session ? currentFolder + "/" + encodeURIComponent(window.session.title) + ".png" : ""
        onAccepted: window.editor.exporter.savePicture(selectedFile)
    }

    FileDialog {
        id: captionsDialog

        title: qsTr("Add captions from a file")
        nameFilters: [qsTr("Captions") + " (*.srt *.vtt)"]
        onAccepted: window.editor.addCaptions(selectedFile)
    }
}
