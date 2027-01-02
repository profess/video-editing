pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// How the selected clip plays and looks: speed, sound, picture.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property bool isVideo: item.trackKind === "video"
    readonly property string clipId: item.id ?? ""

    /// `changes` has params of `set_clip_properties`.
    function change(changes) {
        session.changeClip(changes);
    }

    spacing: 14
    // Slowing down a clip above the main video must not move the video below it.
    onClipIdChanged: ripple.checked = item.onMainTrack ?? true
    Component.onCompleted: ripple.checked = item.onMainTrack ?? true

    // --- speed ---
    ColumnLayout {
        visible: panel.isVideo && !(panel.item.still ?? false)
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Speed")
            onReset: panel.change({
                speed_percent: 100,
                ripple: ripple.checked
            })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Speed")
            from: 10
            to: 400
            highest: 1600
            stepSize: 5
            value: panel.item.speedPercent ?? 100
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    speed_percent: value,
                    ripple: ripple.checked
                })
        }

        Caption {
            Layout.fillWidth: true
            visible: (panel.item.speedPercent ?? 100) !== 100
            text: qsTr("Silent at speeds other than 100 %")
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Move what comes after")
                color: Theme.text
            }

            AppSwitch {
                id: ripple

                enabled: !panel.readOnly
                Accessible.name: qsTr("Move what comes after")
            }
        }
    }

    // --- sound ---
    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Sound")
            onReset: panel.change({
                volume_percent: 100,
                muted: false,
                fade_in_ms: 0,
                fade_out_ms: 0
            })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Volume")
            session: panel.session
            animates: "volume_percent"
            to: 200
            highest: 400
            value: panel.item.volumePercent ?? 100
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    volume_percent: value
                })
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Mute")
                color: Theme.text
            }

            AppSwitch {
                checked: panel.item.muted ?? false
                enabled: !panel.readOnly
                Accessible.name: qsTr("Mute")
                onToggled: {
                    panel.change({
                        muted: checked
                    });
                    checked = Qt.binding(() => panel.item.muted ?? false);
                }
            }
        }

        RowLayout {
            spacing: 12
            uniformCellSizes: true

            TimeField {
                Layout.fillWidth: true
                session: panel.session
                label: qsTr("Fade in")
                value: panel.item.fadeInMs ?? 0
                readOnly: panel.readOnly
                onCommitted: ms => panel.change({
                        fade_in_ms: ms
                    })
            }

            TimeField {
                Layout.fillWidth: true
                session: panel.session
                label: qsTr("Fade out")
                value: panel.item.fadeOutMs ?? 0
                readOnly: panel.readOnly
                onCommitted: ms => panel.change({
                        fade_out_ms: ms
                    })
            }
        }
    }

    // --- picture ---
    ColumnLayout {
        visible: panel.isVideo
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Picture")
            onReset: panel.change({
                fit: "contain",
                scale_percent: 100,
                x_percent: 0,
                y_percent: 0,
                rotation_degrees: 0,
                flip_x: false,
                flip_y: false,
                opacity_percent: 100
            })
        }

        Segmented {
            enabled: !panel.readOnly
            value: panel.item.fit
            options: [
                {
                    value: "contain",
                    label: qsTr("Contain")
                },
                {
                    value: "cover",
                    label: qsTr("Cover")
                },
                {
                    value: "stretch",
                    label: qsTr("Stretch")
                }
            ]
            onChosen: value => panel.change({
                    fit: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Scale")
            session: panel.session
            animates: "scale_percent"
            from: 10
            to: 400
            highest: 1000
            value: panel.item.scalePercent ?? 100
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    scale_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Horizontal")
            session: panel.session
            animates: "x_percent"
            from: -100
            value: panel.item.xPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    x_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Vertical")
            session: panel.session
            animates: "y_percent"
            from: -100
            value: panel.item.yPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    y_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Rotation")
            session: panel.session
            animates: "rotation_degrees"
            unit: "°"
            from: -180
            to: 180
            lowest: -360
            highest: 360
            value: panel.item.rotationDegrees ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    rotation_degrees: value
                })
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Flip horizontally")
                color: Theme.text
            }

            AppSwitch {
                checked: panel.item.flipX ?? false
                enabled: !panel.readOnly
                Accessible.name: qsTr("Flip horizontally")
                onToggled: {
                    panel.change({
                        flip_x: checked
                    });
                    checked = Qt.binding(() => panel.item.flipX ?? false);
                }
            }
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Flip vertically")
                color: Theme.text
            }

            AppSwitch {
                checked: panel.item.flipY ?? false
                enabled: !panel.readOnly
                Accessible.name: qsTr("Flip vertically")
                onToggled: {
                    panel.change({
                        flip_y: checked
                    });
                    checked = Qt.binding(() => panel.item.flipY ?? false);
                }
            }
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Opacity")
            session: panel.session
            animates: "opacity_percent"
            value: panel.item.opacityPercent ?? 100
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    opacity_percent: value
                })
        }
    }

    // --- crop ---
    ColumnLayout {
        visible: panel.isVideo
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Crop")
            resettable: crop.exists
            onReset: panel.session.removeMask()
        }

        MaskEditor {
            id: crop

            objectName: "crop"
            Layout.fillWidth: true
            session: panel.session
            mask: panel.item.mask
            readOnly: panel.readOnly
        }
    }

    // --- look ---
    ColumnLayout {
        visible: panel.isVideo
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Look")
            onReset: panel.change({
                brightness_percent: 0,
                contrast_percent: 0,
                saturation_percent: 0,
                warmth_percent: 0,
                shake_percent: 0
            })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Brightness")
            session: panel.session
            animates: "brightness_percent"
            from: -100
            value: panel.item.brightnessPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    brightness_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Contrast")
            session: panel.session
            animates: "contrast_percent"
            from: -100
            value: panel.item.contrastPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    contrast_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Saturation")
            session: panel.session
            animates: "saturation_percent"
            from: -100
            value: panel.item.saturationPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    saturation_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Warmth")
            session: panel.session
            animates: "warmth_percent"
            from: -100
            value: panel.item.warmthPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    warmth_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Shake")
            value: panel.item.shakePercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    shake_percent: value
                })
        }
    }

    ClipEffects {
        visible: panel.isVideo
        session: panel.session
    }

    // --- transition ---
    ColumnLayout {
        id: transition

        readonly property double longest: panel.item.longestTransitionMs ?? 0
        readonly property string type: panel.item.transition ?? "none"

        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Transition")
            onReset: {
                if (transition.type !== "none")
                    panel.session.changeTransition("none", 500);
            }
        }

        Caption {
            Layout.fillWidth: true
            visible: transition.longest === 0
            wrapMode: Text.Wrap
            text: qsTr("Move it next to another clip for a transition.")
        }

        Segmented {
            visible: transition.longest > 0
            enabled: !panel.readOnly
            value: transition.type
            options: panel.isVideo ? [
                {
                    value: "none",
                    label: qsTr("None")
                },
                {
                    value: "dissolve",
                    label: qsTr("Dissolve")
                },
                {
                    value: "dip_to_black",
                    label: qsTr("Black")
                },
                {
                    value: "dip_to_white",
                    label: qsTr("White")
                }
            ] : [
                {
                    value: "none",
                    label: qsTr("None")
                },
                {
                    value: "crossfade",
                    label: qsTr("Crossfade")
                }
            ]
            onChosen: value => {
                if (value !== transition.type)
                    panel.session.changeTransition(value, panel.item.transitionMs || Math.min(500, transition.longest));
            }
        }

        TimeField {
            Layout.fillWidth: true
            visible: transition.type !== "none"
            session: panel.session
            label: qsTr("Length")
            value: panel.item.transitionMs ?? 0
            readOnly: panel.readOnly
            onCommitted: ms => panel.session.changeTransition(transition.type, ms)
        }
    }
}
