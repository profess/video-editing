import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// How loud a track is, on which side, and whether it gives way to the others.
Popup {
    id: popup

    required property EditorSession session
    required property string trackId
    required property int volumePercent
    required property int panPercent
    required property int duckPercent
    readonly property bool readOnly: session.proposed

    objectName: "trackSoundPopup"
    width: 310
    padding: 14
    // Tracks at the bottom of the window: it moves up as far as needed.
    margins: 8

    background: Rectangle {
        color: Theme.popover
        radius: 8
        border.color: Theme.input
    }

    contentItem: ColumnLayout {
        spacing: 10

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Volume")
            to: 200
            highest: 400
            value: popup.volumePercent
            readOnly: popup.readOnly
            onCommitted: value => popup.session.changeTrack(popup.trackId, {
                    volume_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Left – right")
            from: -100
            value: popup.panPercent
            readOnly: popup.readOnly
            onCommitted: value => popup.session.changeTrack(popup.trackId, {
                    pan_percent: value
                })
        }

        ValueSlider {
            Layout.fillWidth: true
            label: qsTr("Quieter while others are heard")
            value: popup.duckPercent
            readOnly: popup.readOnly
            onCommitted: value => popup.session.changeTrack(popup.trackId, {
                    duck_percent: value
                })
        }
    }
}
