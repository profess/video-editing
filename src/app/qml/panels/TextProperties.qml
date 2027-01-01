pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

// How the selected texts look and move. Shows the values of the one selected last.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property bool several: (item.texts ?? 0) > 1

    /// `style` has params of `set_text_style`.
    function change(style) {
        session.changeText({
            style: style
        });
    }

    spacing: 14

    component Number: ValueSlider {
        property string field

        Layout.fillWidth: true
        readOnly: panel.readOnly
        onCommitted: value => panel.change({
                [field]: value
            })
    }

    component Toggle: RowLayout {
        id: toggle

        property string label
        property string field
        property bool value: false

        Caption {
            Layout.fillWidth: true
            text: toggle.label
            color: Theme.text
        }

        AppSwitch {
            checked: toggle.value
            enabled: !panel.readOnly
            Accessible.name: toggle.label
            onToggled: {
                panel.change({
                    [toggle.field]: checked
                });
                checked = Qt.binding(() => toggle.value);
            }
        }
    }

    /// A colour; with `removable` it may also be absent, which is an empty value.
    component Colour: RowLayout {
        id: colour

        property string label
        property string field
        property string value
        property bool removable: false

        Caption {
            Layout.fillWidth: true
            text: colour.label
            color: Theme.text
        }

        AppButton {
            visible: colour.removable && colour.value !== ""
            implicitHeight: 22
            implicitWidth: 22
            iconName: "x"
            tip: qsTr("None")
            enabled: !panel.readOnly
            onClicked: panel.change({
                [colour.field]: "none"
            })
        }

        Rectangle {
            Layout.preferredWidth: 46
            Layout.preferredHeight: 24
            radius: 5
            color: colour.value || "transparent"
            border.color: Theme.input
            Accessible.role: Accessible.Button
            Accessible.name: colour.label

            TapHandler {
                enabled: !panel.readOnly
                onTapped: {
                    chooser.field = colour.field;
                    chooser.selectedColor = colour.value || "#FFD60A";
                    chooser.open();
                }
            }
        }
    }

    component Choice: RowLayout {
        id: choice

        property string label
        property string field
        property alias options: box.options
        property alias value: box.current

        Caption {
            Layout.fillWidth: true
            text: choice.label
            color: Theme.text
        }

        AppComboBox {
            id: box

            Layout.preferredWidth: 150
            enabled: !panel.readOnly
            Accessible.name: choice.label
            onChosen: value => panel.change({
                    [choice.field]: value
                })
        }
    }

    // --- captions ---
    AppButton {
        visible: (panel.item.caption ?? false) && !panel.several
        text: qsTr("Style all captions like this")
        outlined: true
        enabled: !panel.readOnly
        onClicked: panel.session.styleTrackLikeThis()
    }

    // --- letters ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Letters")
            onReset: panel.change({
                font: "dejavu_sans",
                font_size: 64,
                color: "#FFFFFF",
                bold: false,
                italic: false,
                uppercase: false,
                letter_spacing_percent: 0
            })
        }

        Choice {
            label: qsTr("Font")
            field: "font"
            value: panel.item.font
            options: [["dejavu_sans", "DejaVu Sans"], ["helvetica_neue", "Helvetica Neue"], ["avenir_next", "Avenir Next"], ["futura", "Futura"], ["georgia", "Georgia"], ["didot", "Didot"], ["american_typewriter", "American Typewriter"], ["menlo", "Menlo"], ["impact", "Impact"], ["arial_rounded", "Arial Rounded MT Bold"], ["marker_felt", "Marker Felt"], ["chalkboard", "Chalkboard SE"]].map(font => ({
                        value: font[0],
                        label: font[1],
                        font: font[1]
                    }))
        }

        RowLayout {
            spacing: 4

            AppButton {
                text: "B"
                font.bold: true
                outlined: true
                tip: qsTr("Bold")
                Accessible.name: tip
                checked: panel.item.bold ?? false
                enabled: !panel.readOnly
                onClicked: panel.change({
                    bold: !(panel.item.bold ?? false)
                })
            }

            AppButton {
                text: "I"
                font.italic: true
                outlined: true
                tip: qsTr("Italic")
                Accessible.name: tip
                checked: panel.item.italic ?? false
                enabled: !panel.readOnly
                onClicked: panel.change({
                    italic: !(panel.item.italic ?? false)
                })
            }

            AppButton {
                text: "AA"
                outlined: true
                tip: qsTr("Capitals")
                Accessible.name: tip
                checked: panel.item.uppercase ?? false
                enabled: !panel.readOnly
                onClicked: panel.change({
                    uppercase: !(panel.item.uppercase ?? false)
                })
            }
        }

        Number {
            objectName: "fontSize"
            label: qsTr("Font size")
            field: "font_size"
            unit: "px"
            from: 8
            to: 400
            stepSize: 2
            value: panel.item.fontSize ?? 64
        }

        Colour {
            label: qsTr("Color")
            field: "color"
            value: panel.item.color ?? ""
        }

        Number {
            label: qsTr("Letter spacing")
            field: "letter_spacing_percent"
            from: -20
            value: panel.item.letterSpacingPercent ?? 0
        }
    }

    // --- place ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Place")
            onReset: panel.change({
                position: "bottom",
                align: "left",
                x_percent: 0,
                y_percent: 0,
                width_percent: 0,
                rotation_degrees: 0,
                line_spacing_percent: 100
            })
        }

        Segmented {
            enabled: !panel.readOnly
            value: panel.item.position
            options: [
                {
                    value: "top",
                    label: qsTr("Top")
                },
                {
                    value: "center",
                    label: qsTr("Center")
                },
                {
                    value: "bottom",
                    label: qsTr("Bottom")
                }
            ]
            onChosen: value => panel.change({
                    position: value
                })
        }

        Choice {
            label: qsTr("Align lines")
            field: "align"
            value: panel.item.align
            options: [
                {
                    value: "left",
                    label: qsTr("Left")
                },
                {
                    value: "center",
                    label: qsTr("Center")
                },
                {
                    value: "right",
                    label: qsTr("Right")
                }
            ]
        }

        Number {
            label: qsTr("Horizontal")
            field: "x_percent"
            from: -100
            value: panel.item.xPercent ?? 0
        }

        Number {
            label: qsTr("Vertical")
            field: "y_percent"
            from: -100
            value: panel.item.yPercent ?? 0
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

        Number {
            id: width

            readonly property bool breaks: (panel.item.widthPercent ?? 0) > 0

            visible: breaks
            label: qsTr("Width")
            field: "width_percent"
            from: 10
            value: panel.item.widthPercent ?? 0
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Break long lines")
                color: Theme.text
            }

            AppSwitch {
                checked: width.breaks
                enabled: !panel.readOnly
                Accessible.name: qsTr("Break long lines")
                onToggled: {
                    panel.change({
                        width_percent: checked ? 80 : 0
                    });
                    checked = Qt.binding(() => width.breaks);
                }
            }
        }

        Number {
            label: qsTr("Line spacing")
            field: "line_spacing_percent"
            from: 50
            to: 300
            value: panel.item.lineSpacingPercent ?? 100
        }
    }

    // --- outline, shadow, box ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Outline, shadow, box")
            onReset: panel.change({
                outline_percent: 0,
                outline_color: "#000000",
                shadow_percent: 0,
                background: false,
                box_color: "#000000",
                box_opacity_percent: 50,
                box_corner_percent: 0,
                highlight_color: "none",
                highlight_box_color: "none"
            })
        }

        Number {
            label: qsTr("Outline")
            field: "outline_percent"
            to: 30
            value: panel.item.outlinePercent ?? 0
        }

        Colour {
            visible: (panel.item.outlinePercent ?? 0) > 0
            label: qsTr("Outline color")
            field: "outline_color"
            value: panel.item.outlineColor ?? ""
        }

        Number {
            label: qsTr("Shadow")
            field: "shadow_percent"
            to: 30
            value: panel.item.shadowPercent ?? 0
        }

        Toggle {
            label: qsTr("Background box")
            field: "background"
            value: panel.item.background ?? false
        }

        Colour {
            visible: panel.item.background ?? false
            label: qsTr("Box color")
            field: "box_color"
            value: panel.item.boxColor ?? ""
        }

        Number {
            visible: panel.item.background ?? false
            label: qsTr("Box opacity")
            field: "box_opacity_percent"
            value: panel.item.boxOpacityPercent ?? 50
        }

        Number {
            visible: panel.item.background ?? false
            label: qsTr("Round corners")
            field: "box_corner_percent"
            to: 50
            value: panel.item.boxCornerPercent ?? 0
        }

        Colour {
            visible: panel.item.timed ?? false
            label: qsTr("Spoken word")
            field: "highlight_color"
            removable: true
            value: panel.item.highlightColor ?? ""
        }

        Colour {
            visible: panel.item.timed ?? false
            label: qsTr("Box behind it")
            field: "highlight_box_color"
            removable: true
            value: panel.item.highlightBoxColor ?? ""
        }
    }

    // --- movement ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Movement")
            onReset: panel.change({
                enter: "none",
                leave: "none"
            })
        }

        Choice {
            label: qsTr("Appears")
            field: "enter"
            value: panel.item.enter
            options: [["none", qsTr("At once")], ["fade", qsTr("Fade")], ["pop", qsTr("Pop")], ["rise", qsTr("Rise")], ["type", qsTr("Letter by letter")], ["words", qsTr("Word by word")]].map(way => ({
                        value: way[0],
                        label: way[1]
                    }))
        }

        Choice {
            label: qsTr("Disappears")
            field: "leave"
            value: panel.item.leave
            options: [["none", qsTr("At once")], ["fade", qsTr("Fade")], ["pop", qsTr("Pop")], ["rise", qsTr("Sink")]].map(way => ({
                        value: way[0],
                        label: way[1]
                    }))
        }
    }

    // --- keyframes ---
    ValueSlider {
        visible: !panel.several
        Layout.fillWidth: true
        label: qsTr("Opacity")
        session: panel.session
        animates: "opacity_percent"
        onlyKeyframes: true
        value: panel.item.opacityPercent ?? 100
        readOnly: panel.readOnly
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

    ColorDialog {
        id: chooser

        property string field

        onAccepted: panel.change({
            [field]: selectedColor.toString().toUpperCase()
        })
    }
}
