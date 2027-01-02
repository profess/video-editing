pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// How the selected clip sounds: volume, fades, left and right, and the effects of its sound.
ColumnLayout {
    id: panel

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed

    /// `changes` has params of `set_clip_properties`.
    function change(changes) {
        session.changeClip(changes);
    }

    spacing: 14

    ColumnLayout {
        spacing: 10

        PropertyHeading {
            readOnly: panel.readOnly
            text: qsTr("Sound")
            onReset: panel.change({
                volume_percent: 100,
                muted: false,
                fade_in_ms: 0,
                fade_out_ms: 0,
                pan_percent: 0,
                channels: "stereo"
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

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Left – right")
            from: -100
            value: panel.item.panPercent ?? 0
            readOnly: panel.readOnly
            onCommitted: value => panel.change({
                    pan_percent: value
                })
        }

        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: qsTr("Channels")
                color: Theme.text
            }

            AppComboBox {
                Layout.preferredWidth: 170
                enabled: !panel.readOnly
                Accessible.name: qsTr("Channels")
                current: panel.item.channels ?? "stereo"
                options: [["stereo", qsTr("Stereo")], ["left", qsTr("Left on both sides")], ["right", qsTr("Right on both sides")], ["mono", qsTr("Mono")], ["swapped", qsTr("Swapped")]].map(channels => ({
                            value: channels[0],
                            label: channels[1]
                        }))
                onChosen: value => panel.change({
                        channels: value
                    })
            }
        }
    }

    EffectList {
        name: "soundEffect"
        session: panel.session
        title: qsTr("Sound effects")
        effects: panel.item.soundEffects ?? []
        kinds: panel.session.soundEffectKinds
        onChanged: (effects, mode) => panel.session.changeSoundEffects(effects, mode)
    }
}
