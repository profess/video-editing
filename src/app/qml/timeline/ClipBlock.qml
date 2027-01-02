import QtQuick

// A clip, text or shape on the timeline. It only shows: the track area handles the pointer.
Rectangle {
    id: block

    required property string itemId
    required property string kind
    required property double startMs
    required property double durationMs
    required property string label
    required property string detail
    required property int hue
    required property bool missing
    required property bool ghost
    required property var keyframes
    required property bool disabled
    required property bool hasSound
    required property bool silent
    /// Its blur on faces covers the whole picture, because it shows more of its file now.
    required property bool unsearched
    /// An icon for time that doesn't run evenly forwards, or empty.
    required property string timeSign

    /// Its fill and edge, if all of its kind have the same.
    readonly property var colours: kind === "text" ? ["#4d8b5cf6", "#99a78bfa"] : kind === "shape" ? ["#4df59e0b", "#99fbbf24"] : null

    property double pxPerSecond: 40
    property EditorSession session: null
    property MadeFilesMaker maker: null
    /// Of the file that is being made for it, see `MadeFilesMaker.stateOf`.
    readonly property var work: {
        if (!maker || kind !== "clip")
            return {};
        maker.revision;
        return maker.stateOf(itemId);
    }
    property bool onAudioTrack: false
    property bool selected: false
    property bool dragged: false
    /// The part of the track that can be seen, so that the label of a long clip stays in view.
    property double viewLeft: 0
    property double viewWidth: Infinity

    x: startMs * pxPerSecond / 1000
    width: Math.max(2, durationMs * pxPerSecond / 1000)
    // Drawing takes as long as there are visible items, also those outside the window.
    visible: x + width >= viewLeft && x <= viewLeft + viewWidth
    radius: Theme.radius
    clip: true
    opacity: dragged ? 0.8 : 1
    color: ghost ? "#1a34d399" : colours ? colours[0] : missing ? "#3f1d1d" : Qt.hsla(hue / 360, 0.55, 0.32, 1)
    border.width: selected ? 2 : 1
    border.color: ghost ? Theme.ready : selected ? Theme.primary : colours ? colours[1] : missing ? Theme.destructive : Qt.hsla(hue / 360, 0.6, 0.45, 1)
    Accessible.role: Accessible.ListItem
    Accessible.name: label
    Accessible.selected: selected

    // Clips that are pushed aside slide; the dragged one follows the pointer.
    Behavior on x {
        enabled: !block.dragged && !block.ghost && slide.allowed

        NumberAnimation {
            id: slide

            property bool allowed: false

            duration: 120
            easing.type: Easing.OutCubic
        }
    }
    Component.onCompleted: slide.allowed = true
    onPxPerSecondChanged: {
        slide.allowed = false;
        Qt.callLater(() => slide.allowed = true);
    }

    WaveformItem {
        visible: block.hasSound && viewTo > viewFrom
        session: block.session
        clipId: block.itemId
        startMs: block.startMs
        pxPerSecond: block.pxPerSecond
        // On whole bars, so that they don't change while the timeline scrolls.
        viewFrom: Math.max(0, Math.floor((block.viewLeft - block.x) / 2) * 2)
        viewTo: Math.min(block.width, block.viewLeft + block.viewWidth - block.x)
        silent: block.silent
        x: viewFrom
        width: Math.max(0, viewTo - viewFrom)
        height: block.onAudioTrack ? block.height - 2 : block.height / 3
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
    }

    // Its keyframes; they can't be dragged.
    Repeater {
        model: block.keyframes

        Rectangle {
            required property var modelData

            x: modelData * block.pxPerSecond / 1000 - 3
            y: block.height - 11
            width: 6
            height: 6
            rotation: 45
            color: "white"
        }
    }

    // How far its file is, or that it failed.
    Rectangle {
        objectName: "makingBar"
        visible: block.work.text !== undefined && !block.work.nobody
        width: parent.width
        height: 3
        color: block.work.failed ? Theme.destructive : "#66000000"

        Rectangle {
            width: parent.width * (block.work.progress ?? 0)
            height: parent.height
            color: Theme.primary
        }
    }

    Column {
        x: 8 + Math.max(0, Math.min(block.viewLeft - block.x, block.width - 60))
        y: 6
        width: block.width - x - 6
        spacing: 2

        Text {
            width: parent.width
            text: block.label
            color: "white"
            font.pixelSize: Theme.normal
            font.weight: Font.Medium
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Row {
            width: parent.width
            visible: info.text !== ""
            spacing: 4

            Icon {
                id: sign

                visible: glyph !== ""
                anchors.verticalCenter: parent.verticalCenter
                glyph: block.timeSign
                sourceSize: Qt.size(11, 11)
                color: "white"
            }

            Text {
                id: info

                objectName: "blockDetail"
                width: parent.width - (sign.visible ? sign.width + parent.spacing : 0)
                text: block.unsearched ? qsTr("Blur faces again") : block.work.text ?? block.detail
                color: block.unsearched ? "#fbbf24" : "#b3ffffff"
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }
    }
}
