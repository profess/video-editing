pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The effects of the clip selected last, in the order in which they are applied. Every change is one
// undo step. It sends the whole list; with several clips selected only the effect that changed, so
// that the other effects of the other clips stay.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property bool readOnly: session.proposed
    readonly property var effects: session.selection.effects ?? []
    readonly property int most: 8
    readonly property bool several: (session.selection.clips ?? 0) > 1

    /// The list as `set_effects` takes it.
    function current() {
        return effects.map((effect, place) => {
            const entry = {
                type: effect.type,
                enabled: effect.enabled
            };
            // Where it is now, so that it keeps its mask and keyframes.
            if (!several)
                entry.was = place;
            for (const setting of effect.settings)
                // An amount that changes over time keeps its keyframes if it is left out.
                if (!(effect.animated && setting.name === "amount_percent"))
                    entry[setting.name] = setting.value;
            return entry;
        });
    }

    function change(index, name, value) {
        const list = current();
        list[index][name] = value;
        if (several)
            session.changeEffects([list[index]], "add");
        else
            session.changeEffects(list);
    }

    function move(index, to) {
        const list = current();
        list.splice(to, 0, list.splice(index, 1)[0]);
        session.shownMask = -1;
        session.changeEffects(list);
    }

    function remove(index) {
        const list = current();
        if (several) {
            session.changeEffects([{
                    type: list[index].type
                }], "remove");
            return;
        }
        list.splice(index, 1);
        session.shownMask = -1;
        session.changeEffects(list);
    }

    function add(type) {
        if (several) {
            session.changeEffects([{
                    type: type
                }], "add");
            return;
        }
        session.changeEffects(current().concat([{
                type: type
            }]));
    }

    spacing: 10

    PropertyHeading {
        text: qsTr("Effects")
        readOnly: panel.readOnly
        resettable: panel.effects.length > 0
        onReset: panel.session.changeEffects([])
    }

    // The model is a number: a list would be a new one at every movement of the playhead if the
    // clip has keyframes, and a slider that is being dragged would be lost.
    Repeater {
        model: panel.effects.length

        ColumnLayout {
            id: row

            required property int index
            // While the list gets shorter, a row can outlive its effect for a moment.
            readonly property var effect: panel.effects[index] ?? ({
                    label: "",
                    enabled: false,
                    searched: false,
                    animated: false,
                    mask: ({}),
                    settings: []
                })

            // Several clips are changed by type, which must say which effect is meant.
            readonly property bool unclear: panel.several && panel.effects.filter(other => other.type === effect.type).length > 1 || panel.several && effect.searched
            // The strength changes over time in one of several clips, so they can't all get the same.
            readonly property bool frozen: panel.several && (panel.session.selection.animatedEffects ?? []).includes(effect.type)
            readonly property bool limited: (effect.mask ?? ({})).shape !== undefined

            objectName: "effect" + index
            spacing: 6

            RowLayout {
                spacing: 2

                AppSwitch {
                    objectName: "switch"
                    Layout.rightMargin: 6
                    visible: !row.unclear
                    checked: row.effect.enabled
                    enabled: !panel.readOnly && !row.frozen
                    Accessible.name: row.effect.label
                    onToggled: {
                        panel.change(row.index, "enabled", checked);
                        checked = Qt.binding(() => row.effect.enabled);
                    }
                }

                Caption {
                    Layout.fillWidth: true
                    text: row.effect.searched ? qsTr("Blurred faces") : row.effect.label
                    color: Theme.text
                    elide: Text.ElideRight
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "chevron-up"
                    tip: qsTr("Apply it earlier")
                    visible: !panel.several
                    enabled: !panel.readOnly && row.index > 0
                    onClicked: panel.move(row.index, row.index - 1)
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "chevron-down"
                    tip: qsTr("Apply it later")
                    visible: !panel.several
                    enabled: !panel.readOnly && row.index < panel.effects.length - 1
                    onClicked: panel.move(row.index, row.index + 1)
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "x"
                    tip: qsTr("Remove the effect")
                    visible: !row.unclear
                    enabled: !panel.readOnly
                    onClicked: panel.remove(row.index)
                }
            }

            Repeater {
                model: row.effect.enabled && !row.unclear ? row.effect.settings.length : 0

                ValueSlider {
                    required property int index
                    readonly property var setting: row.effect.settings[index] ?? ({
                            name: "",
                            label: "",
                            unit: "",
                            from: 0,
                            to: 100,
                            value: 0
                        })

                    Layout.fillWidth: true
                    session: panel.session
                    animates: setting.name === "amount_percent" ? "effect_amount:" + row.index : ""
                    label: setting.label
                    unit: setting.unit
                    from: setting.from
                    to: setting.to
                    value: setting.value
                    readOnly: panel.readOnly || row.frozen
                    onCommitted: value => panel.change(row.index, setting.name, value)
                }
            }

            AppButton {
                objectName: "onlyHere" + row.index
                text: row.limited ? qsTr("Only on a part") : qsTr("Only here…")
                tip: qsTr("Limit the effect to a part of the picture")
                outlined: true
                visible: row.effect.enabled && !row.unclear
                checked: panel.session.shownMask === row.index
                enabled: !panel.readOnly && !(panel.several && (panel.session.selection.twice ?? []).includes(row.effect.type))
                onClicked: {
                    if (panel.session.shownMask === row.index) {
                        panel.session.shownMask = -1;
                        return;
                    }
                    panel.session.shownMask = row.index;
                    if (!row.limited)
                        panel.session.changeMask({}, row.index);
                }
            }

            MaskEditor {
                Layout.fillWidth: true
                visible: panel.session.shownMask === row.index && row.effect.enabled && !row.unclear
                session: panel.session
                effect: row.index
                mask: row.effect.mask
                readOnly: panel.readOnly
            }
        }
    }

    AppButton {
        id: button

        objectName: "addEffect"
        text: qsTr("Add effect")
        iconName: "plus"
        outlined: true
        enabled: !panel.readOnly && panel.effects.length < panel.most
        onClicked: menu.popup(button, 0, button.height + 4)

        AppMenu {
            id: menu

            objectName: "effectMenu"
            // Longer than a small window: then its list scrolls.
            height: Math.min(implicitHeight, (Overlay.overlay?.height ?? implicitHeight) - 20)

            Instantiator {
                model: panel.session.effectKinds
                onObjectAdded: (index, item) => menu.insertAction(index, item)
                onObjectRemoved: (index, item) => menu.removeAction(item)

                delegate: Action {
                    required property var modelData

                    text: modelData.label
                    onTriggered: panel.add(modelData.type)
                }
            }
        }
    }
}
