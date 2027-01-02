pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Toolbar, ruler, tracks and playhead.
Item {
    id: panel

    required property EditorSession session
    required property MadeFilesMaker maker
    property bool agentEditing: false
    readonly property alias controller: controller
    readonly property var selectedIds: session.selectedIds
    readonly property bool dragging: controller.draggedId !== ""

    /// A library file at a scene position. Returns whether it is over the tracks.
    function dragMedia(assetId, x, y, overwrite) {
        const at = view.mapFromItem(null, x, y);
        if (!view.contains(at)) {
            controller.cancel();
            return false;
        }
        controller.dragMedia(assetId, at.x + area.scrollX, at.y + area.scrollY, overwrite);
        return true;
    }

    /// Zooms and keeps the time at `x` (in the view) in its place.
    function zoom(factor, x = view.width / 2) {
        const time = (area.scrollX + x) / controller.pxPerSecond;
        controller.zoom(factor);
        area.scrollTo(time * controller.pxPerSecond - x, area.scrollY);
    }

    function showCaptions() {
        captions.open();
    }

    CaptionsDialog {
        id: captions

        session: panel.session
    }

    TimelineController {
        id: controller

        session: panel.session
        viewWidth: view.width
    }

    Connections {
        target: panel.session.playback

        // While playing, the view turns the page when the playhead leaves it.
        function onPlayheadChanged() {
            if (!panel.session.playback.playing)
                return;
            const x = panel.session.playback.playheadMs * controller.pxPerSecond / 1000;
            if (x > area.scrollX + view.width || x < area.scrollX)
                area.scrollTo(x - 40, area.scrollY);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // --- toolbar ---
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            spacing: 2

            AppButton {
                iconName: "scissors"
                tip: qsTr("Split at playhead (S)")
                enabled: !panel.session.proposed
                onClicked: panel.session.split()
            }

            AppButton {
                iconName: "trash-2"
                tip: qsTr("Delete selection (⌫)")
                enabled: panel.session.selectedId !== "" && !panel.session.proposed
                onClicked: panel.session.deleteSelection(false)
            }

            AppButton {
                iconName: "trash-2"
                tint: Theme.warning
                tip: qsTr("Ripple delete: close the gap (⇧⌫)")
                enabled: panel.session.can.rippleDelete ?? false
                onClicked: panel.session.deleteSelection(true)
            }

            AppButton {
                iconName: "type"
                tip: qsTr("Add text at playhead (T)")
                enabled: !panel.session.proposed
                onClicked: panel.session.addText()
            }

            AppButton {
                objectName: "shapeButton"
                iconName: "shapes"
                tip: qsTr("Add a shape at the playhead")
                enabled: !panel.session.proposed
                onClicked: shapeMenu.open()

                AppMenu {
                    id: shapeMenu
                    objectName: "shapeMenu"

                    y: parent.height

                    Action {
                        text: qsTr("Rectangle")
                        onTriggered: panel.session.addShape("rectangle")
                    }

                    Action {
                        text: qsTr("Ellipse")
                        onTriggered: panel.session.addShape("ellipse")
                    }

                    Action {
                        text: qsTr("Triangle")
                        onTriggered: panel.session.addShape("triangle")
                    }

                    Action {
                        text: qsTr("Star")
                        onTriggered: panel.session.addShape("star")
                    }

                    Action {
                        text: qsTr("Arrow")
                        onTriggered: panel.session.addShape("arrow")
                    }

                    MenuSeparator {}

                    Action {
                        text: qsTr("Background")
                        onTriggered: panel.session.addShape("background")
                    }

                    Action {
                        text: qsTr("Cinema bars")
                        onTriggered: panel.session.addShape("bars")
                    }
                }
            }

            AppButton {
                objectName: "captionsButton"
                iconName: "captions"
                tip: panel.session.captions.why || qsTr("Captions…")
                enabled: panel.session.can.captions ?? false
                onClicked: panel.showCaptions()
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 18
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                color: Theme.input
            }

            AppButton {
                iconName: "magnet"
                tip: qsTr("Snap to edges and playhead")
                checked: controller.snapping
                onClicked: controller.snapping = !controller.snapping
            }

            AppButton {
                text: qsTr("Track")
                iconName: "plus"
                enabled: !panel.session.proposed
                onClicked: trackMenu.open()

                AppMenu {
                    id: trackMenu

                    y: parent.height

                    Action {
                        text: qsTr("Video")
                        onTriggered: panel.session.addTrack("video")
                    }

                    Action {
                        text: qsTr("Audio")
                        onTriggered: panel.session.addTrack("audio")
                    }

                    Action {
                        text: qsTr("Overlay")
                        onTriggered: panel.session.addTrack("overlay")
                    }
                }
            }

            Caption {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                rightPadding: 8
                text: controller.rejection || (panel.width > 980 ? qsTr("Drag to move · drop on a clip to insert · ⌥ overwrite · ⇧ ripple trim") : "")
                color: controller.rejection ? Theme.warning : Theme.faint
            }

            AppButton {
                iconName: "zoom-out"
                tip: qsTr("Zoom out")
                onClicked: panel.zoom(1 / 1.5)
            }

            AppButton {
                iconName: "zoom-in"
                tip: qsTr("Zoom in")
                onClicked: panel.zoom(1.5)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            visible: panel.session.proposed || panel.agentEditing
            color: panel.session.proposed ? "#1a0ea5e9" : "#1af59e0b"

            Caption {
                anchors.verticalCenter: parent.verticalCenter
                x: 12
                text: panel.session.proposed ? qsTr("Proposed (not saved)") : qsTr("The agent is editing. If you edit now, its result will wait for you as out of date.")
                color: panel.session.proposed ? Theme.proposal : Theme.warning
            }
        }

        Divider {}

        // --- ruler, headers and tracks ---
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Item {
                id: ruler

                x: Theme.headerWidth
                width: parent.width - x
                height: 28
                clip: true

                Repeater {
                    id: ticks

                    readonly property double step: controller.tickMs * controller.pxPerSecond / 1000
                    readonly property int first: Math.floor(area.scrollX / step)

                    model: Math.max(0, Math.ceil(ruler.width / step) + 1)

                    Item {
                        id: tick

                        required property int index
                        readonly property double ms: (ticks.first + index) * controller.tickMs

                        x: ms * controller.pxPerSecond / 1000 - area.scrollX
                        height: ruler.height

                        Rectangle {
                            width: 1
                            height: parent.height
                            color: Theme.border
                        }

                        Caption {
                            x: 4
                            anchors.verticalCenter: parent.verticalCenter
                            text: panel.session.formatShort(tick.ms)
                            font.pixelSize: 10
                        }
                    }

                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.SizeHorCursor
                    preventStealing: true
                    onPressed: event => controller.scrub(event.x + area.scrollX)
                    onPositionChanged: event => controller.scrub(event.x + area.scrollX)
                }
            }

            Rectangle {
                y: ruler.height
                width: parent.width
                height: 1
                color: Theme.border
            }

            // The headers move up and down with the tracks.
            Item {
                y: view.y
                width: Theme.headerWidth
                height: view.height
                clip: true

                Column {
                    y: -area.scrollY
                    width: parent.width

                    Caption {
                        height: controller.zoneHeight
                        leftPadding: 10
                        verticalAlignment: Text.AlignVCenter
                        text: panel.session.proposed ? "" : qsTr("Drop to add a video track")
                        color: Theme.faint
                    }

                    Repeater {
                        model: panel.session.tracks

                        TrackHeader {
                            width: Theme.headerWidth
                            height: controller.rowHeight
                            session: panel.session
                        }
                    }

                    Caption {
                        height: controller.zoneHeight
                        leftPadding: 10
                        verticalAlignment: Text.AlignVCenter
                        text: panel.session.proposed ? "" : qsTr("Drop to add an audio track")
                        color: Theme.faint
                    }
                }

                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: Theme.border
                }
            }

            Item {
                id: view

                x: Theme.headerWidth
                y: ruler.height + 1
                width: parent.width - x
                height: parent.height - y
                clip: true

                Item {
                    id: area

                    property double scrollX: 0
                    property double scrollY: 0
                    readonly property double maxX: Math.max(0, width - view.width)
                    readonly property double maxY: Math.max(0, height - view.height)

                    function scrollTo(x, y) {
                        scrollX = Math.max(0, Math.min(x, maxX));
                        scrollY = Math.max(0, Math.min(y, maxY));
                    }

                    x: -scrollX
                    y: -scrollY
                    width: Math.max(controller.contentWidth, view.width)
                    height: rows.height
                    onMaxXChanged: scrollTo(scrollX, scrollY)
                    onMaxYChanged: scrollTo(scrollX, scrollY)

                    Column {
                        id: rows

                        width: parent.width

                        Item {
                            width: 1
                            height: controller.zoneHeight
                        }

                        Repeater {
                            model: panel.session.tracks

                            Item {
                                id: track

                                required property var items
                                required property bool hidden
                                required property bool locked
                                required property string kind

                                width: rows.width
                                height: controller.rowHeight

                                Rectangle {
                                    width: parent.width
                                    height: 1
                                    y: -1
                                    color: Theme.border
                                }

                                Repeater {
                                    model: track.items

                                    ClipBlock {
                                        y: 4
                                        height: controller.rowHeight - 9
                                        pxPerSecond: controller.pxPerSecond
                                        selected: panel.selectedIds.includes(itemId)
                                        session: panel.session
                                        maker: panel.maker
                                        onAudioTrack: track.kind === "audio"
                                        dragged: itemId === controller.draggedId
                                        viewLeft: area.scrollX
                                        viewWidth: view.width
                                        opacity: track.hidden || disabled ? 0.4 : dragged ? 0.8 : 1
                                    }
                                }

                                // A transition: a light over the cut, as long as it plays.
                                Repeater {
                                    model: track.items

                                    Rectangle {
                                        required property double startMs
                                        required property double transitionMs

                                        x: (startMs - transitionMs / 2) * controller.pxPerSecond / 1000
                                        y: 4
                                        width: transitionMs * controller.pxPerSecond / 1000
                                        height: controller.rowHeight - 9
                                        visible: transitionMs > 0

                                        gradient: Gradient {
                                            orientation: Gradient.Horizontal

                                            GradientStop {
                                                position: 0
                                                color: "#00ffffff"
                                            }
                                            GradientStop {
                                                position: 0.5
                                                color: "#99ffffff"
                                            }
                                            GradientStop {
                                                position: 1
                                                color: "#00ffffff"
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    visible: track.locked
                                    color: "#66000000"
                                }

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: 1
                                    color: Theme.border
                                }
                            }
                        }

                        Item {
                            width: 1
                            height: controller.zoneHeight
                        }
                    }

                    // Where a new track would get the dragged clip.
                    Rectangle {
                        readonly property var ghost: controller.ghost

                        visible: ghost.kind !== undefined
                        x: (ghost.startMs ?? 0) * controller.pxPerSecond / 1000
                        y: ghost.kind === "audio" ? area.height - controller.zoneHeight + 2 : 2
                        width: Math.max(2, (ghost.durationMs ?? 0) * controller.pxPerSecond / 1000)
                        height: controller.zoneHeight - 4
                        radius: Theme.radius
                        color: "#1a34d399"
                        border.color: Theme.ready

                        Caption {
                            x: 8
                            width: parent.width - 16
                            anchors.verticalCenter: parent.verticalCenter
                            text: parent.ghost.label ?? ""
                            color: Theme.ready
                        }
                    }
                }

                // It stays in place while the tracks scroll below it, so a drag goes on meanwhile.
                MouseArea {
                    id: mouse

                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: {
                        if (pressed && panel.dragging)
                            return shape;
                        return containsMouse ? shape : Qt.ArrowCursor;
                    }

                    property int shape: Qt.ArrowCursor

                    function updateShape(event) {
                        const action = controller.actionAt(event.x + area.scrollX, event.y + area.scrollY);
                        shape = action === "trim" ? Qt.SizeHorCursor : action === "move" ? Qt.OpenHandCursor : Qt.ArrowCursor;
                    }

                    onPressed: event => {
                        view.forceActiveFocus();
                        updateShape(event);
                        controller.press(event.x + area.scrollX, event.y + area.scrollY);
                    }
                    onPositionChanged: event => {
                        if (pressed)
                            controller.move(event.x + area.scrollX, event.y + area.scrollY, event.modifiers & Qt.ShiftModifier, event.modifiers & Qt.AltModifier);
                        else
                            updateShape(event);
                    }
                    onReleased: event => controller.release(event.modifiers & Qt.ControlModifier, event.modifiers & Qt.ShiftModifier)
                    onCanceled: controller.cancel()
                    onWheel: event => {
                        const dx = event.pixelDelta.x || event.angleDelta.x / 2;
                        const dy = event.pixelDelta.y || event.angleDelta.y / 2;
                        if (event.modifiers & Qt.ControlModifier) {
                            panel.zoom(Math.exp((dy || dx) / 200), event.x);
                        } else if (event.modifiers & Qt.ShiftModifier && !dx) {
                            area.scrollTo(area.scrollX - dy, area.scrollY);
                        } else {
                            area.scrollTo(area.scrollX - dx, area.scrollY - dy);
                        }
                    }
                }

                PinchHandler {
                    target: null
                    onScaleChanged: delta => panel.zoom(delta, centroid.position.x)
                }

                ScrollBar {
                    id: horizontal

                    anchors.bottom: parent.bottom
                    width: parent.width
                    orientation: Qt.Horizontal
                    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    size: view.width / area.width
                    position: area.scrollX / area.width
                    onPositionChanged: if (pressed)
                        area.scrollTo(position * area.width, area.scrollY)
                }

                ScrollBar {
                    anchors.right: parent.right
                    height: parent.height
                    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    size: view.height / area.height
                    position: area.scrollY / area.height
                    onPositionChanged: if (pressed)
                        area.scrollTo(area.scrollX, position * area.height)
                }
            }

            // --- playhead ---
            Item {
                id: lane

                readonly property int room: 8  // for the marker's left half at 0

                x: Theme.headerWidth - room
                width: parent.width - x
                height: parent.height
                clip: true

                Item {
                    id: playhead

                    x: lane.room + panel.session.playback.playheadMs * controller.pxPerSecond / 1000 - area.scrollX
                    height: parent.height

                    Rectangle {
                        width: 1
                        height: parent.height
                        color: Theme.playhead
                    }

                    Rectangle {
                        x: -5
                        y: 3
                        width: 11
                        height: 11
                        rotation: 45
                        color: Theme.playhead
                        border.width: head.activeFocus ? 2 : 0
                        border.color: Theme.text
                    }

                    MouseArea {
                        id: head

                        property double grab: 0

                        x: -9
                        width: 19
                        height: ruler.height
                        cursorShape: Qt.SizeHorCursor
                        preventStealing: true
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Slider
                        Accessible.name: qsTr("Playhead at %1").arg(panel.session.formatTime(panel.session.playback.playheadMs))
                        onPressed: event => {
                            forceActiveFocus();
                            grab = event.x - 9;
                        }
                        onPositionChanged: event => controller.scrub(mapToItem(view, event.x, 0).x - grab + area.scrollX)

                        Keys.onPressed: event => {
                            const second = event.modifiers & Qt.ShiftModifier;
                            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                                const direction = event.key === Qt.Key_Left ? -1 : 1;
                                if (second) {
                                    panel.session.playback.pause();
                                    panel.session.playback.seek(panel.session.playback.playheadMs + direction * 1000);
                                } else {
                                    panel.session.playback.step(direction);
                                }
                                event.accepted = true;
                            }
                        }
                    }
                }
            }
        }
    }
}
