import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A number with a slider for usual values and a field for all allowed ones. One change when
// the slider is let go, or the field is left. Esc brings back the old number.
ColumnLayout {
    id: control

    property string label
    property string unit: "%"
    property double value: 0
    /// The slider's range; the field may allow more.
    property double from: 0
    property double to: 100
    property double lowest: from
    property double highest: to
    property double stepSize: 1
    /// How many decimals the field takes. Keyframes are whole numbers all the same.
    property int decimals: 0
    property bool readOnly: false
    /// The property to animate, if this one can be. Then there are buttons for keyframes.
    property string animates
    property EditorSession session: null
    /// There is no constant value: every change is a keyframe.
    property bool onlyKeyframes: false

    readonly property var item: session ? session.selection : ({})
    readonly property bool animated: animates !== "" && (item.animated ?? []).includes(animates)
    /// A keyframe belongs to one item, so there are none while several are selected.
    readonly property bool several: (item.clips ?? 0) + (item.texts ?? 0) + (item.shapes ?? 0) > 1
    readonly property bool atPlayhead: {
        if (!session || animates === "")
            return false;
        const now = session.playback.playheadMs;
        return now >= (item.startMs ?? 0) && now <= (item.endMs ?? 0);
    }
    /// A moment of the file comes more than once, or stands still (`retime_clip`).
    readonly property bool mixed: item.direction === "mixed"
    readonly property bool locked: readOnly || ((animated || onlyKeyframes) && (several || mixed || !atPlayhead))

    signal committed(double value)

    /// As the field shows it.
    function rounded(number) {
        const factor = Math.pow(10, decimals);
        return Math.round(number * factor) / factor;
    }

    function commit(wanted) {
        if (wanted !== value) {
            if (animated || onlyKeyframes)
                session.setKeyframe(animates, Math.round(wanted));
            else
                committed(wanted);
        }
        field.show();  // the edit may have been refused
    }

    spacing: 3
    onValueChanged: field.show()

    RowLayout {
        Caption {
            Layout.fillWidth: true
            text: control.label
        }

        AppButton {
            visible: control.animated && !control.several
            implicitHeight: 22
            implicitWidth: 22
            iconName: "x"
            tip: qsTr("Remove the animation")
            enabled: !control.readOnly
            onClicked: control.session.removeAnimation(control.animates)
        }

        AppButton {
            visible: control.animates !== "" && !control.several
            implicitHeight: 22
            implicitWidth: 22
            tip: qsTr("Set a keyframe at the playhead")
            enabled: !control.readOnly && !control.mixed && control.atPlayhead
            onClicked: control.session.setKeyframe(control.animates, Math.round(control.value))

            Rectangle {
                anchors.centerIn: parent
                width: 8
                height: 8
                rotation: 45
                color: control.animated ? Theme.primary : "transparent"
                border.color: Theme.primary
            }
        }

        TextField {
            id: field
            objectName: "valueField"

            property bool invalid: false

            function show() {
                text = control.rounded(control.value);
                invalid = false;
            }

            Layout.preferredWidth: 52
            implicitHeight: 22
            padding: 2
            rightPadding: 6
            readOnly: control.locked
            opacity: readOnly ? 0.5 : 1
            horizontalAlignment: Text.AlignRight
            color: Theme.text
            font.pixelSize: Theme.normal
            selectByMouse: true
            Accessible.name: control.label
            Component.onCompleted: show()
            onEditingFinished: {
                // Or Return would store the value as it is shown, which can be rounded.
                if (text.trim() === String(control.rounded(control.value)))
                    return show();
                const wanted = Number(text.trim().replace(/\s*(%|px|°)$/, ""));
                invalid = text.trim() === "" || wanted !== control.rounded(wanted) || wanted < control.lowest || wanted > control.highest;
                if (!invalid)
                    control.commit(wanted);
            }
            onAccepted: focus = false
            Keys.onEscapePressed: {
                show();
                focus = false;
            }

            background: Rectangle {
                radius: Theme.radius
                color: Theme.card
                border.color: field.invalid ? Theme.destructive : field.activeFocus ? Theme.faint : Theme.input
            }
        }

        Caption {
            Layout.preferredWidth: 14
            text: control.unit
        }
    }

    Slider {
        id: slider

        Layout.fillWidth: true
        from: control.from
        to: control.to
        stepSize: control.stepSize
        snapMode: Slider.SnapAlways
        enabled: !control.locked
        focusPolicy: Qt.NoFocus
        implicitHeight: 18
        palette.dark: Theme.primary
        palette.midlight: Theme.input
        Accessible.name: control.label
        onMoved: field.text = control.rounded(value)
        onPressedChanged: {
            if (!pressed)
                control.commit(control.rounded(value));
        }

        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: slider.topPadding + (slider.availableHeight - height) / 2
            implicitWidth: 14
            implicitHeight: 14
            radius: 7
            color: Theme.primary
            opacity: slider.enabled ? 1 : 0.5
        }

        Binding on value {
            value: control.value
            when: !slider.pressed
        }
    }
}
