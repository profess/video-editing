import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The language model with the user's own key, and the speech model.
AppDialog {
    id: dialog

    required property ModelSettings settings
    required property SpeechModel speech
    required property MadeStorage madeFiles
    property string problem

    title: qsTr("Settings")
    width: 460
    onAboutToShow: {
        server.text = settings.server;
        agentModel.text = settings.agentModel;
        visionModel.text = settings.visionModel;
        seesImages.checked = settings.agentSeesImages;
        findFaces.checked = settings.findFaces;
        key.clear();
        problem = "";
        kept.visible = false;
        madeFiles.refresh();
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

        Divider {
            Layout.topMargin: 12
        }

        SpeechModelCard {
            Layout.fillWidth: true
            Layout.topMargin: 8
            speech: dialog.speech
        }

        Divider {
            Layout.topMargin: 12
        }

        RowLayout {
            Layout.topMargin: 8
            spacing: 8

            AppSwitch {
                id: findFaces

                objectName: "findFaces"
                Accessible.name: qsTr("Find faces in videos")
            }

            ColumnLayout {
                spacing: 0

                Caption {
                    text: qsTr("Find faces in videos")
                    color: Theme.text
                }

                Caption {
                    text: qsTr("Happens on this Mac. Needed to blur or follow faces.")
                }
            }
        }

        Divider {
            Layout.topMargin: 12
        }

        Label {
            text: qsTr("Improved footage (stabilised, without noise …)")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Caption {
                objectName: "madeUsed"
                Layout.fillWidth: true
                text: qsTr("Uses %1 of at most").arg(dialog.madeFiles.used)
            }

            AppComboBox {
                objectName: "madeLimit"
                options: dialog.madeFiles.limits.map(gigabytes => ({
                            value: gigabytes,
                            label: qsTr("%1 GB").arg(gigabytes)
                        }))
                current: dialog.madeFiles.limit
                Accessible.name: qsTr("Room for improved footage")
                onChosen: gigabytes => dialog.madeFiles.limit = gigabytes
            }

            AppButton {
                objectName: "emptyMade"
                text: qsTr("Empty now")
                outlined: true
                onClicked: kept.visible = dialog.madeFiles.emptyNow()
            }
        }

        Caption {
            id: kept

            Layout.fillWidth: true
            visible: false
            wrapMode: Text.Wrap
            text: qsTr("What the open project or an export needs was kept.")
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
                    if (dialog.problem !== "")
                        return;
                    dialog.settings.findFaces = findFaces.checked;
                    dialog.accept();
                }
            }
        }
    }
}
