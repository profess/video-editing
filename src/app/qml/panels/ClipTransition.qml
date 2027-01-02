pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// How the selected clips follow the ones before them: the kind, its length and its settings.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property bool isVideo: item.trackKind === "video"
    readonly property double longest: item.longestTransitionMs ?? 0
    readonly property string type: item.transition ?? "none"
    /// The row of the table for this type; null without a transition.
    readonly property var kind: session.transitionKinds.find(kind => kind.type === type) ?? null

    /// Another type, with its usual settings.
    function choose(type) {
        if (type !== panel.type)
            session.changeTransition({
                type: type,
                duration_ms: item.transitionMs || Math.min(500, longest)
            });
    }

    /// The same type; what isn't sent would get its usual value.
    function change(changes) {
        const all = {
            type: type,
            duration_ms: item.transitionMs
        };
        if (kind.angles !== "none")
            all.angle_degrees = item.transitionAngle;
        if (kind.hasColor)
            all.color = item.transitionColor;
        if (kind.easing !== "")
            all.easing = item.transitionEasing;
        session.changeTransition(Object.assign(all, changes));
    }

    spacing: 10

    PropertyHeading {
        readOnly: panel.readOnly
        text: qsTr("Transition")
        onReset: {
            if (panel.type !== "none")
                panel.session.changeTransition({
                    type: "none"
                });
        }
    }

    Caption {
        Layout.fillWidth: true
        visible: panel.longest === 0
        wrapMode: Text.Wrap
        text: qsTr("Move it next to another clip for a transition.")
    }

    AppButton {
        id: button

        objectName: "transitionType"
        visible: panel.longest > 0
        text: panel.kind?.label ?? qsTr("None")
        iconName: "chevron-down"
        outlined: true
        enabled: !panel.readOnly
        onClicked: (panel.isVideo ? pictures : sounds).popup(button, 0, button.height + 4)

        component Group: AppMenu {
            id: group

            required property string name

            Instantiator {
                model: panel.session.transitionKinds.filter(kind => kind.group === group.name && kind.type !== "crossfade")
                onObjectAdded: (index, item) => group.insertAction(index, item)
                onObjectRemoved: (index, item) => group.removeAction(item)

                delegate: Action {
                    required property var modelData

                    text: modelData.label
                    onTriggered: panel.choose(modelData.type)
                }
            }
        }

        AppMenu {
            id: pictures

            objectName: "transitionMenu"

            Action {
                text: qsTr("None")
                onTriggered: panel.choose("none")
            }

            Group {
                name: "fade"
                title: qsTr("Fades")
            }

            Group {
                name: "wipe"
                title: qsTr("Wipes")
            }

            Group {
                name: "movement"
                title: qsTr("Movements")
            }
        }

        AppMenu {
            id: sounds

            Action {
                text: qsTr("None")
                onTriggered: panel.choose("none")
            }

            Action {
                text: qsTr("Crossfade")
                onTriggered: panel.choose("crossfade")
            }
        }
    }

    TimeField {
        Layout.fillWidth: true
        visible: panel.type !== "none"
        session: panel.session
        label: qsTr("Length")
        value: panel.item.transitionMs ?? 0
        readOnly: panel.readOnly
        onCommitted: ms => panel.change({
                duration_ms: ms
            })
    }

    ValueSlider {
        Layout.fillWidth: true
        visible: panel.kind?.angles === "any"
        label: qsTr("Angle")
        unit: "°"
        to: 360
        value: panel.item.transitionAngle ?? 0
        readOnly: panel.readOnly
        onCommitted: value => panel.change({
                angle_degrees: value
            })
    }

    Segmented {
        visible: panel.kind?.angles === "quarter"
        enabled: !panel.readOnly
        value: panel.item.transitionAngle
        options: [
            {
                value: 180,
                label: "←"
            },
            {
                value: 0,
                label: "→"
            },
            {
                value: 270,
                label: "↑"
            },
            {
                value: 90,
                label: "↓"
            }
        ]
        onChosen: value => panel.change({
                angle_degrees: value
            })
    }

    ColorRow {
        Layout.fillWidth: true
        visible: panel.kind?.hasColor ?? false
        label: qsTr("Colour")
        value: panel.item.transitionColor ?? ""
        readOnly: panel.readOnly
        onChosen: color => panel.change({
                color: color
            })
    }

    AppComboBox {
        Layout.fillWidth: true
        visible: (panel.kind?.easing ?? "") !== ""
        enabled: !panel.readOnly
        Accessible.name: qsTr("Curve")
        current: panel.item.transitionEasing
        options: [
            {
                value: "linear",
                label: qsTr("Even speed")
            },
            {
                value: "ease_in",
                label: qsTr("Slow at the start")
            },
            {
                value: "ease_out",
                label: qsTr("Slow at the end")
            },
            {
                value: "ease_in_out",
                label: qsTr("Slow at both ends")
            }
        ]
        onChosen: value => panel.change({
                easing: value
            })
    }
}
