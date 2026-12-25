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
        session.checkMedia()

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
                text: qsTr("Export…")
                shortcut: "Ctrl+E"
                enabled: window.session !== null
                onTriggered: window.editor.exporter.begin()
            }

            Action {
                text: qsTr("Duplicate Project…")
                shortcut: "Ctrl+Shift+S"
                enabled: window.session !== null
                onTriggered: duplicateDialog.open()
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
                text: qsTr("Delete")
                enabled: window.canEdit && window.session.selectedId !== ""
                onTriggered: window.session.deleteSelection(false)
            }

            Action {
                text: qsTr("Ripple Delete")
                enabled: window.canEdit && window.session.selection.kind === "clip"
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
                text: qsTr("Add Text at Playhead")
                enabled: window.canEdit
                onTriggered: window.session.addText()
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
                text: window.session?.playing ? qsTr("Pause") : qsTr("Play")
                enabled: (window.session?.durationMs ?? 0) > 0
                onTriggered: window.session.togglePlaying()
            }

            Action {
                text: qsTr("Go to Start")
                enabled: window.session !== null
                onTriggered: window.session.seek(0)
            }

            Action {
                text: qsTr("Go to End")
                enabled: window.session !== null
                onTriggered: window.session.seek(window.session.durationMs)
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
        onActivated: window.session.togglePlaying()
    }

    Key {
        sequence: "Left"
        onActivated: window.session.step(-1)
    }

    Key {
        sequence: "Right"
        onActivated: window.session.step(1)
    }

    Key {
        sequence: "Home"
        onActivated: window.session.seek(0)
    }

    Key {
        sequence: "End"
        onActivated: window.session.seek(window.session.durationMs)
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

    ShortcutsDialog {
        id: shortcuts
    }

    SettingsDialog {
        id: settings

        settings: window.app.settings
        speech: window.app.speech
    }

    NewProjectDialog {
        id: newProject

        onAccepted: createDialog.open()
    }

    FileDialog {
        id: createDialog

        title: qsTr("New project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: window.app.projectExtension
        nameFilters: [qsTr("Video projects") + " (*." + window.app.projectExtension + ")"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.MoviesLocation)
        onAccepted: window.leave(() => window.app.create(selectedFile, newProject.size.width, newProject.size.height, newProject.fps))
    }

    FileDialog {
        id: openDialog

        title: qsTr("Open project")
        nameFilters: [qsTr("Video projects") + " (*." + window.app.projectExtension + ")"]
        onAccepted: window.leave(() => window.app.open(selectedFile))
    }

    FileDialog {
        id: duplicateDialog

        title: qsTr("Duplicate project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: window.app.projectExtension
        nameFilters: [qsTr("Video projects") + " (*." + window.app.projectExtension + ")"]
        onAccepted: window.app.duplicate(selectedFile)
    }
}
