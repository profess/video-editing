pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// The part of the picture that is shown of the selected clips, or where one of their effects works.
ColumnLayout {
    id: panel

    required property EditorSession session
    /// The place of the effect in the clip's list; -1 for the clip itself.
    property int effect: -1
    /// As in `session.selection`; empty if there is none.
    property var mask: ({})
    property bool readOnly: false

    readonly property bool exists: (mask ?? ({})).shape !== undefined
    readonly property bool fixed: exists && mask.fixed
    readonly property bool person: exists && mask.shape === "person"
    /// An effect before this one that moves the picture away from the outline of the person.
    readonly property var mover: {
        if (!person || effect < 0)
            return undefined;
        return (session.selection.effects ?? []).slice(0, effect).find(other => other.enabled && ["mirror", "glitch", "wave", "zoom_blur"].includes(other.type));
    }
    readonly property double aspect: session.selection.pictureAspect ?? 1
    readonly property bool square: fixed && mask.shape === "rectangle" && Math.abs(mask.width * aspect - mask.height) < 0.2

    function change(changes) {
        session.changeMask(changes, effect);
    }

    /// Also keeps a square a square.
    function resize(name, value) {
        const changes = {
            [name]: value
        };
        if (square && name === "width")
            changes.height = value * aspect;
        if (square && name === "height")
            changes.width = value / aspect;
        change(changes);
    }

    spacing: 10

    component Number: ValueSlider {
        property string field

        Layout.fillWidth: true
        readOnly: panel.readOnly
        value: panel.exists ? (panel.mask[field] ?? 0) : 0
        onCommitted: value => panel.resize(field, value)
    }

    Segmented {
        objectName: "maskShape"
        visible: !panel.exists || panel.fixed || panel.person
        enabled: !panel.readOnly
        value: !panel.exists ? "none" : panel.square ? "square" : panel.mask.shape
        options: [
            {
                value: "none",
                label: qsTr("None")
            },
            {
                value: "rectangle",
                label: qsTr("Rectangle")
            },
            {
                value: "square",
                label: qsTr("Square")
            },
            {
                value: "ellipse",
                label: qsTr("Ellipse")
            },
            {
                value: "person",
                label: qsTr("Person"),
                disabled: panel.session.selection.anyStill ?? false
            }
        ]
        onChosen: value => {
            if (value === "none") {
                if (panel.exists)
                    panel.session.removeMask(panel.effect);
            } else if (value === "square") {
                const height = Math.min(panel.fixed ? panel.mask.height : 60, 300 * panel.aspect);
                panel.change({
                    shape: "rectangle",
                    height: height,
                    width: height / panel.aspect
                });
            } else if (value !== panel.mask?.shape || panel.square) {
                const changes = {
                    shape: value
                };
                if (panel.square && value === "rectangle")
                    changes.width = Math.min(300, panel.mask.width * 1.5);
                panel.change(changes);
            }
        }
    }

    Caption {
        objectName: "personOnlyVideos"
        visible: panel.session.selection.anyStill ?? false
        text: qsTr("Person: only for videos")
    }

    RowLayout {
        visible: panel.exists && !panel.fixed && !panel.person

        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: panel.exists && panel.mask.moving ? qsTr("This area moves. Its place can't be changed here.") : qsTr("This mask has several areas. Their places can't be changed here.")
        }

        AppButton {
            // Blurred faces are taken away as a whole.
            visible: !(panel.mask?.searched ?? false)
            text: qsTr("Remove")
            enabled: !panel.readOnly
            onClicked: panel.session.removeMask(panel.effect)
        }
    }

    ColumnLayout {
        visible: panel.fixed
        spacing: 10

        Number {
            label: qsTr("Horizontal")
            field: "x"
            decimals: 1
            stepSize: 0.5
            lowest: -100
            highest: 200
        }

        Number {
            label: qsTr("Vertical")
            field: "y"
            decimals: 1
            stepSize: 0.5
            lowest: -100
            highest: 200
        }

        Number {
            objectName: "maskWidth"
            label: qsTr("Width")
            field: "width"
            decimals: 1
            stepSize: 0.5
            from: 1
            lowest: 0.1
            highest: 300
        }

        Number {
            label: qsTr("Height")
            field: "height"
            decimals: 1
            stepSize: 0.5
            from: 1
            lowest: 0.1
            highest: 300
        }

        Number {
            visible: panel.fixed && panel.mask.shape === "rectangle"
            label: qsTr("Round corners")
            field: "corner"
            to: 50
        }

        Number {
            label: qsTr("Rotation")
            field: "rotation"
            unit: "°"
            from: -180
            to: 180
            lowest: -360
            highest: 360
        }
    }

    Number {
        visible: panel.exists && !panel.person
        label: qsTr("Soft edge")
        field: "feather"
        to: 50
    }

    Caption {
        objectName: "personOrder"
        Layout.fillWidth: true
        visible: panel.mover !== undefined
        wrapMode: Text.Wrap
        text: qsTr("Move it above %1, or the outline lies beside the person").arg(panel.mover?.label ?? "")
    }

    RowLayout {
        visible: panel.exists && !panel.mask.searched

        Caption {
            Layout.fillWidth: true
            text: panel.person ? qsTr("Everything but the person") : qsTr("Everything but this area")
            color: Theme.text
        }

        AppSwitch {
            checked: panel.mask?.inverted ?? false
            enabled: !panel.readOnly
            Accessible.name: panel.person ? qsTr("Everything but the person") : qsTr("Everything but this area")
            onToggled: {
                panel.change({
                    inverted: checked
                });
                checked = Qt.binding(() => panel.mask?.inverted ?? false);
            }
        }
    }
}
