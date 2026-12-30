pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The effects of the selected clip, in the order in which they are applied. Every change sends the
// whole list and is one undo step.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property bool readOnly: session.proposed
    readonly property var effects: session.selection.effects ?? []
    readonly property int most: 8

    /// The list as `set_effects` takes it.
    function current() {
        return effects.map(effect => {
            const entry = {
                type: effect.type,
                enabled: effect.enabled
            };
            for (const setting of effect.settings)
                entry[setting.name] = setting.value;
            return entry;
        });
    }

    function change(index, name, value) {
        const list = current();
        list[index][name] = value;
        session.changeEffects(list);
    }

    function move(index, to) {
        const list = current();
        list.splice(to, 0, list.splice(index, 1)[0]);
        session.changeEffects(list);
    }

    function remove(index) {
        const list = current();
        list.splice(index, 1);
        session.changeEffects(list);
    }

    function add(type) {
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
                    settings: []
                })

            objectName: "effect" + index
            spacing: 6

            RowLayout {
                spacing: 2

                AppSwitch {
                    Layout.rightMargin: 6
                    checked: row.effect.enabled
                    enabled: !panel.readOnly
                    Accessible.name: row.effect.label
                    onToggled: {
                        panel.change(row.index, "enabled", checked);
                        checked = Qt.binding(() => row.effect.enabled);
                    }
                }

                Caption {
                    Layout.fillWidth: true
                    text: row.effect.label
                    color: Theme.text
                    elide: Text.ElideRight
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "chevron-up"
                    tip: qsTr("Apply it earlier")
                    enabled: !panel.readOnly && row.index > 0
                    onClicked: panel.move(row.index, row.index - 1)
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "chevron-down"
                    tip: qsTr("Apply it later")
                    enabled: !panel.readOnly && row.index < panel.effects.length - 1
                    onClicked: panel.move(row.index, row.index + 1)
                }

                AppButton {
                    implicitWidth: 22
                    implicitHeight: 22
                    iconName: "x"
                    tip: qsTr("Remove the effect")
                    enabled: !panel.readOnly
                    onClicked: panel.remove(row.index)
                }
            }

            Repeater {
                model: row.effect.enabled ? row.effect.settings.length : 0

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
                    label: setting.label
                    unit: setting.unit
                    from: setting.from
                    to: setting.to
                    value: setting.value
                    readOnly: panel.readOnly
                    onCommitted: value => panel.change(row.index, setting.name, value)
                }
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
