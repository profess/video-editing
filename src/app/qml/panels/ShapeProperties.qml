pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// How the selected shapes look and move. Shows the values of the one selected last.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property bool several: (item.shapes ?? 0) > 1

    /// `style` is that of `update_shape`.
    function change(style) {
        session.changeShape({
            style: style
        });
    }

    spacing: 14

    component Number: ValueSlider {
        property string field

        Layout.fillWidth: true
        session: panel.session
        readOnly: panel.readOnly
        onCommitted: value => panel.change({
                [field]: value
            })
    }

    component Colour: ColorRow {
        property string field

        readOnly: panel.readOnly
        onChosen: color => panel.change({
                [field]: color
            })
    }

    // --- colour ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Color")
            onReset: panel.change({
                color: "#FFFFFF",
                second_color: "none",
                gradient_degrees: 0,
                opacity_percent: 100
            })
        }

        Colour {
            label: qsTr("Color")
            field: "color"
            value: panel.item.color ?? ""
        }

        Colour {
            label: qsTr("Gradient to")
            field: "second_color"
            removable: true
            value: panel.item.secondColor ?? ""
        }

        Number {
            visible: (panel.item.secondColor ?? "") !== ""
            label: qsTr("Direction")
            field: "gradient_degrees"
            unit: "°"
            to: 360
            value: panel.item.gradientDegrees ?? 0
        }

        Number {
            label: qsTr("Opacity")
            field: "opacity_percent"
            animates: "opacity_percent"
            value: panel.item.opacityPercent ?? 100
        }
    }

    // --- place ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Place")
            onReset: panel.change({
                x_percent: 0,
                y_percent: 0,
                width_percent: 30,
                height_percent: 30,
                rotation_degrees: 0
            })
        }

        Number {
            label: qsTr("Horizontal")
            field: "x_percent"
            animates: "x_percent"
            decimals: 2
            from: -100
            lowest: -200
            highest: 200
            value: panel.item.xPercent ?? 0
        }

        Number {
            label: qsTr("Vertical")
            field: "y_percent"
            animates: "y_percent"
            decimals: 2
            from: -100
            lowest: -200
            highest: 200
            value: panel.item.yPercent ?? 0
        }

        Number {
            label: qsTr("Width")
            field: "width_percent"
            decimals: 2
            from: 1
            lowest: 0.1
            highest: 300
            value: panel.item.widthPercent ?? 30
        }

        Number {
            objectName: "shapeHeight"
            label: qsTr("Height")
            field: "height_percent"
            decimals: 2
            from: 1
            lowest: 0.1
            highest: 300
            value: panel.item.heightPercent ?? 30
        }

        Number {
            label: qsTr("Rotation")
            field: "rotation_degrees"
            unit: "°"
            from: -180
            to: 180
            lowest: -360
            highest: 360
            value: panel.item.rotationDegrees ?? 0
        }

        ValueSlider {
            visible: !panel.several
            Layout.fillWidth: true
            label: qsTr("Scale")
            session: panel.session
            animates: "scale_percent"
            onlyKeyframes: true
            from: 10
            to: 400
            highest: 1000
            value: panel.item.scalePercent ?? 100
            readOnly: panel.readOnly
        }
    }

    // --- edge ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Edge")
            onReset: panel.change({
                corner_percent: 0,
                outline_percent: 0,
                outline_color: "#000000",
                filled: true
            })
        }

        Number {
            visible: panel.item.shape === "rectangle"
            label: qsTr("Round corners")
            field: "corner_percent"
            to: 50
            value: panel.item.cornerPercent ?? 0
        }

        Number {
            label: qsTr("Outline")
            field: "outline_percent"
            decimals: 2
            stepSize: 0.5
            to: 20
            value: panel.item.outlinePercent ?? 0
        }

        Colour {
            visible: (panel.item.outlinePercent ?? 0) > 0
            label: qsTr("Outline color")
            field: "outline_color"
            value: panel.item.outlineColor ?? ""
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Filled")
                color: Theme.text
            }

            AppSwitch {
                checked: panel.item.filled ?? true
                enabled: !panel.readOnly
                Accessible.name: qsTr("Filled")
                onToggled: {
                    panel.change({
                        filled: checked
                    });
                    checked = Qt.binding(() => panel.item.filled ?? true);
                }
            }
        }
    }

    // --- movement ---
    RowLayout {
        Caption {
            Layout.fillWidth: true
            text: qsTr("Grows while shown")
            color: Theme.text
        }

        AppComboBox {
            Layout.preferredWidth: 150
            enabled: !panel.readOnly
            Accessible.name: qsTr("Grows while shown")
            current: panel.item.reveal
            options: [["none", qsTr("No")], ["right", qsTr("To the right")], ["left", qsTr("To the left")], ["down", qsTr("Down")], ["up", qsTr("Up")]].map(way => ({
                        value: way[0],
                        label: way[1]
                    }))
            onChosen: value => panel.change({
                    reveal: value
                })
        }
    }
}
