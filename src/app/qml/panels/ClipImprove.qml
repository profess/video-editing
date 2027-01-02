pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// What is done to the file of the selected clip before it is shown. It takes a while, so the app
// makes new files in the background.
ColumnLayout {
    id: panel

    required property EditorSession session
    required property MadeFilesMaker maker
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property bool hasPicture: item.trackKind === "video" && !(item.still ?? false)
    readonly property bool any: calm > 0 || (item.pictureNoisePercent ?? 0) > 0 || (item.isolateVoicePercent ?? 0) > 0 || (item.deinterlace ?? false) || (item.smoothMotion ?? false)
    readonly property int calm: item.stabilisePercent ?? 0
    /// A mask that moves on one of the clips: its places would no longer fit a stabilised picture.
    readonly property bool maskMoves: item.maskMoves ?? false
    readonly property bool slow: (item.speedPercent ?? 100) < 100 || (item.speeds ?? []).some(part => part.percent !== 0 && Math.abs(part.percent) < 100)
    /// `{progress, text, failed}`, or empty if there is nothing to do.
    readonly property var work: {
        maker.revision;
        return item.id ? maker.stateOf(item.id) : {};
    }

    /// `changes` has params of `set_processing`.
    function change(changes) {
        session.changeProcessing(changes);
    }

    component Switch: RowLayout {
        id: row

        property string label
        property bool value
        property bool possible: true

        signal switched(bool on)

        Caption {
            Layout.fillWidth: true
            text: row.label
            color: Theme.text
        }

        AppSwitch {
            checked: row.value
            enabled: !panel.readOnly && row.possible
            Accessible.name: row.label
            onToggled: {
                row.switched(checked);
                checked = Qt.binding(() => row.value);  // the edit may have been refused
            }
        }
    }

    spacing: 10

    PropertyHeading {
        readOnly: panel.readOnly
        text: qsTr("Improve")
        onReset: {
            if (!panel.any)
                return;
            const changes = {
                isolate_voice_percent: 0
            };
            if (panel.hasPicture)
                Object.assign(changes, {
                    stabilise_percent: 0,
                    picture_noise_percent: 0,
                    deinterlace: false,
                    smooth_motion: false
                });
            panel.change(changes);
        }
    }

    Caption {
        objectName: "improveState"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        text: panel.work.text ?? ""
        color: panel.work.failed ? Theme.destructive : Theme.muted
    }

    ValueSlider {
        objectName: "stabilise"
        Layout.fillWidth: true
        visible: panel.hasPicture
        label: qsTr("Stabilise")
        value: panel.calm
        readOnly: panel.readOnly || panel.maskMoves
        onCommitted: value => panel.change({
                stabilise_percent: value
            })
    }

    Caption {
        objectName: "stabiliseNote"
        Layout.fillWidth: true
        visible: panel.hasPicture && text !== ""
        wrapMode: Text.Wrap
        text: {
            if (panel.maskMoves)
                return qsTr("Not together with blurred faces or moving masks");
            if (panel.calm === 0)
                return "";
            // Enlarged by 1 + 0.25 · strength.
            const cut = qsTr("Cuts off %1 % of the width and height").arg(Math.round(100 - 100 / (1 + panel.calm / 400)));
            return panel.item.effectArea ? cut + ". " + qsTr("Check the areas of effects: the picture moves") : cut;
        }
    }

    ValueSlider {
        Layout.fillWidth: true
        visible: panel.hasPicture
        label: qsTr("Reduce picture noise")
        value: panel.item.pictureNoisePercent ?? 0
        readOnly: panel.readOnly
        onCommitted: value => panel.change({
                picture_noise_percent: value
            })
    }

    ValueSlider {
        Layout.fillWidth: true
        visible: panel.item.hasSound ?? true
        label: qsTr("Isolate the voice")
        value: panel.item.isolateVoicePercent ?? 0
        readOnly: panel.readOnly
        onCommitted: value => panel.change({
                isolate_voice_percent: value
            })
    }

    Switch {
        Layout.fillWidth: true
        visible: panel.hasPicture
        label: qsTr("Deinterlace")
        value: panel.item.deinterlace ?? false
        onSwitched: on => panel.change({
                deinterlace: on
            })
    }

    // What is set can always be seen and taken away, also at another speed or from another Mac.
    Switch {
        id: smooth

        objectName: "smoothMotion"
        Layout.fillWidth: true
        visible: panel.hasPicture && (panel.slow || value)
        label: qsTr("Smooth slow motion")
        value: panel.item.smoothMotion ?? false
        possible: panel.session.canSmoothMotion || value
        onSwitched: on => panel.change({
                smooth_motion: on
            })
    }

    Caption {
        objectName: "smoothNote"
        Layout.fillWidth: true
        visible: smooth.visible && !panel.session.canSmoothMotion
        wrapMode: Text.Wrap
        text: smooth.value ? qsTr("Needs macOS 15.4. This Mac shows ordinary slow motion.") : qsTr("Needs macOS 15.4")
    }
}
