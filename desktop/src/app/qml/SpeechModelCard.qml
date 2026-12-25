import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Offers the download that the transcript needs.
ColumnLayout {
    id: card

    required property SpeechModel speech

    spacing: 8

    Caption {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: card.speech.error !== "" ? Theme.destructive : Theme.muted
        text: card.speech.ready ? qsTr("The speech model is installed.") : card.speech.error !== "" ? qsTr("The download failed: %1").arg(card.speech.error) : card.speech.downloading ? qsTr("Downloading the speech model… %1 %").arg(Math.floor(card.speech.progress * 100)) : qsTr("To let the agent find what is said, download the speech model once (490 MB). Your videos stay on this Mac for this.")
    }

    ProgressBar {
        Layout.fillWidth: true
        visible: card.speech.downloading
        value: card.speech.progress
        palette.dark: Theme.primary
        palette.midlight: Theme.input
    }

    AppButton {
        visible: !card.speech.ready
        text: card.speech.downloading ? qsTr("Cancel") : qsTr("Download")
        iconName: card.speech.downloading ? "x" : "download"
        outlined: true
        onClicked: card.speech.downloading ? card.speech.cancel() : card.speech.download()
    }
}
