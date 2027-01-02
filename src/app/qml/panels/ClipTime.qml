pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// How time runs in the selected clip, if not at one speed: a menu of ready-made changes, and what
// the clip does now.
ColumnLayout {
    id: panel

    required property EditorSession session
    /// Whether what comes after the clip moves with it.
    required property bool ripple
    readonly property var item: session.selection
    readonly property double startMs: item.startMs ?? 0
    readonly property double endMs: item.endMs ?? 0
    readonly property bool forwards: item.direction === "forwards"
    /// Speeds of its parts: {atMs, endMs, percent}. Empty at one constant speed.
    readonly property var speeds: item.speeds ?? []

    /// `params` of `retime_clip`.
    function retime(params) {
        session.retime(Object.assign({
            ripple: ripple
        }, params));
    }

    /// Speeds at evenly spaced moments of the whole clip.
    function ramp(percents) {
        const step = (endMs - startMs) / (percents.length - 1);
        retime({
            mode: "ramp",
            points: percents.map((percent, i) => ({
                        at_ms: Math.round(startMs + i * step),
                        speed_percent: percent
                    }))
        });
    }

    spacing: 10

    RowLayout {
        visible: panel.speeds.length > 0

        Caption {
            Layout.fillWidth: true
            objectName: "speedNow"
            color: Theme.text
            text: panel.item.direction === "backwards" ? qsTr("Backwards") : panel.item.changing ? qsTr("Changing speed") : qsTr("%1 %").arg(panel.item.speedPercent)
        }

        AppButton {
            text: qsTr("Normal")
            outlined: true
            enabled: button.enabled
            onClicked: panel.retime({
                mode: "normal"
            })
        }
    }

    // The speed over time; the line is at 0.
    Canvas {
        id: graph

        readonly property var speeds: panel.speeds

        Layout.fillWidth: true
        implicitHeight: 60
        visible: panel.speeds.length > 0
        onSpeedsChanged: requestPaint()
        onPaint: {
            const context = getContext("2d");
            context.reset();
            if (speeds.length === 0)
                return;
            const percents = speeds.map(part => part.percent);
            const high = Math.max(100, ...percents);
            const low = Math.min(0, ...percents);
            const length = speeds[speeds.length - 1].endMs;
            const x = ms => ms / length * width;
            const y = percent => 4 + (high - percent) / (high - low) * (height - 8);
            context.strokeStyle = String(Theme.input);
            context.beginPath();
            context.moveTo(0, y(0));
            context.lineTo(width, y(0));
            context.stroke();
            context.strokeStyle = String(Theme.primary);
            context.lineWidth = 1.5;
            context.beginPath();
            speeds.forEach((part, i) => {
                if (i === 0)
                    context.moveTo(x(part.atMs), y(part.percent));
                else
                    context.lineTo(x(part.atMs), y(part.percent));
                context.lineTo(x(part.endMs), y(part.percent));
            });
            context.stroke();
        }
    }

    Caption {
        Layout.fillWidth: true
        visible: panel.speeds.length > 0
        wrapMode: Text.Wrap
        text: panel.item.direction === "mixed" ? qsTr("Heard from 25 to 400 %. Keyframes can’t be set on a clip with a freeze or a loop.") : qsTr("Heard from 25 to 400 %")
    }

    AppButton {
        id: button

        objectName: "changeOverTime"
        text: qsTr("Change over time")
        iconName: "chevron-down"
        outlined: true
        enabled: !panel.session.proposed && (panel.item.clips ?? 0) === 1
        onClicked: menu.popup(button, 0, button.height + 4)

        AppMenu {
            id: menu

            Action {
                text: qsTr("Speed up")
                enabled: panel.forwards
                onTriggered: panel.ramp([100, 300])
            }

            Action {
                text: qsTr("Slow down")
                enabled: panel.forwards
                onTriggered: panel.ramp([100, 40])
            }

            Action {
                text: qsTr("Slow in the middle")
                enabled: panel.forwards
                onTriggered: panel.ramp([100, 40, 100])
            }

            Action {
                text: qsTr("Backwards")
                onTriggered: panel.retime({
                    mode: "reverse"
                })
            }

            Action {
                text: qsTr("Forwards and back")
                onTriggered: panel.retime({
                    mode: "boomerang"
                })
            }

            AppMenu {
                id: repeats

                title: qsTr("Repeat")

                Instantiator {
                    model: [2, 3, 5]
                    onObjectAdded: (index, item) => repeats.insertAction(index, item)
                    onObjectRemoved: (index, item) => repeats.removeAction(item)

                    delegate: Action {
                        required property int modelData

                        text: qsTr("%1 times").arg(modelData)
                        onTriggered: panel.retime({
                            mode: "loop",
                            times: modelData
                        })
                    }
                }
            }

            Action {
                readonly property double now: panel.session.playback.playheadMs

                text: qsTr("Freeze here for 1 s")
                enabled: now >= panel.startMs && now <= panel.endMs
                onTriggered: panel.retime({
                    mode: "freeze",
                    at_ms: now,
                    hold_ms: 1000
                })
            }

            Action {
                text: qsTr("Normal")
                enabled: panel.speeds.length > 0 || (panel.item.speedPercent ?? 100) !== 100
                onTriggered: panel.retime({
                    mode: "normal"
                })
            }
        }
    }
}
