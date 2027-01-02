pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

// The edge of the selected clip's mask over the preview, or of that of the effect that is open in
// the inspector. Its middle and corners can be dragged. Covers the whole canvas.
Item {
    id: outline

    required property EditorSession session
    readonly property var item: session.selection
    readonly property int effect: session.shownMask
    readonly property var mask: (effect < 0 ? item.mask : (item.effects ?? [])[effect]?.mask) ?? ({})
    readonly property bool shown: item.kind === "clip" && (item.clips ?? 0) === 1 && mask.shape !== undefined && mask.width > 0 && !session.playback.playing
    readonly property bool draggable: shown && mask.fixed && !session.proposed
    /// Window pixels for each canvas pixel.
    readonly property double zoom: width / session.canvasWidth
    /// What a drag has changed so far; null without one.
    property var dragged: null
    readonly property var frame: shown ? place(dragged ?? mask) : ({
            x: 0,
            y: 0,
            width: 0,
            height: 0,
            angle: 0
        })

    /// An area on the canvas: its middle and size in canvas pixels, and its angle in degrees.
    function place(area) {
        const at = (x, y) => session.fromPicture(item.id, Qt.point(x, y));
        const middle = at(area.x, area.y);
        const right = at(area.x + 50, area.y);
        const below = at(area.x, area.y + 50);
        const across = Qt.point(right.x - middle.x, right.y - middle.y);
        const down = Qt.point(below.x - middle.x, below.y - middle.y);
        const mirrored = across.x * down.y - across.y * down.x < 0;
        return {
            x: middle.x,
            y: middle.y,
            width: Math.hypot(across.x, across.y) * area.width / 50,
            height: Math.hypot(down.x, down.y) * area.height / 50,
            angle: Math.atan2(across.y, across.x) * 180 / Math.PI + (mirrored ? -mask.rotation : mask.rotation)
        };
    }

    function moved(frame, x, y) {
        const middle = session.toPicture(item.id, Qt.point(x, y));
        const limited = value => Math.round(Math.max(-100, Math.min(200, value)) * 10) / 10;
        return {
            x: limited(middle.x),
            y: limited(middle.y),
            width: mask.width,
            height: mask.height
        };
    }

    /// The corner opposite to (`across`, `down`), each -1 or 1, stays where it is.
    function stretched(frame, across, down, x, y) {
        const angle = frame.angle * Math.PI / 180;
        const cos = Math.cos(angle);
        const sin = Math.sin(angle);
        const fixedX = frame.x - across * frame.width / 2 * cos + down * frame.height / 2 * sin;
        const fixedY = frame.y - across * frame.width / 2 * sin - down * frame.height / 2 * cos;
        const size = (pixels, before, percent) => Math.round(Math.max(1, Math.min(300, pixels / before * percent)) * 10) / 10;
        const result = moved(frame, (fixedX + x) / 2, (fixedY + y) / 2);
        result.width = size(Math.abs((x - fixedX) * cos + (y - fixedY) * sin), frame.width, mask.width);
        result.height = size(Math.abs((y - fixedY) * cos - (x - fixedX) * sin), frame.height, mask.height);
        return result;
    }

    Item {
        visible: outline.shown
        x: outline.frame.x * outline.zoom - width / 2
        y: outline.frame.y * outline.zoom - height / 2
        width: outline.frame.width * outline.zoom
        height: outline.frame.height * outline.zoom
        rotation: outline.frame.angle

        Rectangle {
            anchors.fill: parent
            visible: outline.mask.shape === "rectangle"
            radius: (outline.mask.corner ?? 0) / 100 * Math.min(width, height)
            color: "transparent"
            border.color: Theme.proposal
        }

        Shape {
            id: ellipse

            anchors.fill: parent
            visible: outline.mask.shape === "ellipse"

            ShapePath {
                strokeColor: Theme.proposal
                strokeWidth: 1
                fillColor: "transparent"

                PathAngleArc {
                    centerX: ellipse.width / 2
                    centerY: ellipse.height / 2
                    radiusX: ellipse.width / 2
                    radiusY: ellipse.height / 2
                    sweepAngle: 360
                }
            }
        }

        Repeater {
            // The middle, then the corners.
            model: outline.draggable ? [[0, 0], [-1, -1], [1, -1], [1, 1], [-1, 1]] : []

            Rectangle {
                id: handle

                required property var modelData
                readonly property bool isMiddle: modelData[0] === 0

                objectName: "maskHandle" + (modelData[0] + 1) + (modelData[1] + 1)
                x: (modelData[0] + 1) / 2 * parent.width - width / 2
                y: (modelData[1] + 1) / 2 * parent.height - height / 2
                width: 9
                height: 9
                radius: isMiddle ? 5 : 1
                color: Theme.proposal
                border.color: Theme.background

                MouseArea {
                    property var before: null
                    /// From the mouse to the point that is dragged, in canvas pixels.
                    property point off

                    function mouse(event) {
                        const at = mapToItem(outline, event.x, event.y);
                        return Qt.point(at.x / outline.zoom, at.y / outline.zoom);
                    }

                    anchors.fill: parent
                    anchors.margins: -5
                    cursorShape: handle.isMiddle ? Qt.SizeAllCursor : Qt.CrossCursor
                    preventStealing: true
                    onPressed: event => {
                        const centre = mapToItem(outline, width / 2, height / 2);
                        const at = mouse(event);
                        before = outline.frame;
                        off = Qt.point(centre.x / outline.zoom - at.x, centre.y / outline.zoom - at.y);
                    }
                    onPositionChanged: event => {
                        const at = mouse(event);
                        const x = at.x + off.x;
                        const y = at.y + off.y;
                        outline.dragged = handle.isMiddle ? outline.moved(before, x, y) : outline.stretched(before, handle.modelData[0], handle.modelData[1], x, y);
                    }
                    onReleased: {
                        if (outline.dragged)
                            outline.session.changeMask(outline.dragged, outline.effect);
                        outline.dragged = null;
                    }
                    onCanceled: outline.dragged = null
                }
            }
        }
    }
}
