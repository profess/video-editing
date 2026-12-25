import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The language model with the user's own key, and the speech model.
AppDialog {
    id: dialog

    required property ModelSettings settings
    required property SpeechModel speech
    property string problem

    title: qsTr("Settings")
    width: 460
    onAboutToShow: {
        server.text = settings.server;
        agentModel.text = settings.agentModel;
        visionModel.text = settings.visionModel;
        seesImages.checked = settings.agentSeesImages;
        key.clear();
        problem = "";
        settings.clearTest();
    }
    onClosed: key.clear()

    component Label: Caption {
        Layout.topMargin: 6
        color: Theme.muted
    }

    contentItem: ColumnLayout {
        spacing: 5

        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("The agent works with any language model that has an OpenAI-compatible server. It gets the timeline, the transcript and your requests; for shot descriptions, also single frames.")
        }

        Label {
            text: qsTr("API key")
        }

        RowLayout {
            Layout.fillWidth: true

            AppTextField {
                id: key

                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: dialog.settings.keySaved ? qsTr("Saved in the Keychain. Enter another to replace it.") : dialog.settings.hasKey ? qsTr("Set by the environment") : qsTr("Kept in the macOS Keychain")
                Accessible.name: qsTr("API key")
            }

            AppButton {
                visible: dialog.settings.keySaved
                text: qsTr("Remove")
                outlined: true
                onClicked: dialog.settings.removeKey()
            }
        }

        Label {
            text: qsTr("Server")
        }

        AppTextField {
            id: server

            Layout.fillWidth: true
            Accessible.name: qsTr("Server")
        }

        Label {
            text: qsTr("Model of the agent")
        }

        AppTextField {
            id: agentModel

            Layout.fillWidth: true
            Accessible.name: qsTr("Model of the agent")
        }

        RowLayout {
            Layout.topMargin: 4
            spacing: 8

            AppSwitch {
                id: seesImages

                Accessible.name: explanation.text
            }

            Caption {
                id: explanation

                text: qsTr("This model accepts images, so the agent may look at frames")
            }
        }

        Label {
            text: qsTr("Model that describes the shots (must accept images)")
        }

        AppTextField {
            id: visionModel

            Layout.fillWidth: true
            Accessible.name: qsTr("Model that describes the shots")
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 12
            Layout.preferredHeight: 1
            color: Theme.border
        }

        SpeechModelCard {
            Layout.fillWidth: true
            Layout.topMargin: 8
            speech: dialog.speech
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: text !== ""
            text: dialog.problem !== "" ? dialog.problem : dialog.settings.testState === "ok" ? qsTr("It works.") : dialog.settings.testState === "running" ? qsTr("Asking the model…") : dialog.settings.testError
            color: dialog.problem === "" && dialog.settings.testState === "ok" ? Theme.ready : dialog.problem === "" && dialog.settings.testState === "running" ? Theme.muted : Theme.destructive
            font.pixelSize: Theme.normal
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 12
            spacing: 8

            AppButton {
                text: qsTr("Test")
                outlined: true
                enabled: dialog.settings.testState !== "running"
                onClicked: {
                    dialog.problem = "";
                    dialog.settings.test(server.text, agentModel.text, key.text);
                }
            }

            Item {
                Layout.fillWidth: true
            }

            AppButton {
                text: qsTr("Cancel")
                outlined: true
                onClicked: dialog.reject()
            }

            AppButton {
                text: qsTr("Save")
                primary: true
                onClicked: {
                    dialog.problem = dialog.settings.save(server.text, agentModel.text, visionModel.text, seesImages.checked, key.text);
                    if (dialog.problem === "")
                        dialog.accept();
                }
            }
        }
    }
}
