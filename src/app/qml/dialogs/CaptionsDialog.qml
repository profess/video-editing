pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Makes captions of what is said, as one step to undo.
AppDialog {
    id: dialog

    required property EditorSession session
    readonly property var facts: session.captions
    property string look
    property string track

    title: qsTr("Captions")
    width: 440
    onAboutToShow: {
        look = facts.look ?? "plain";
        track = facts.tracks?.[0]?.value ?? "";
        words.value = facts.words ?? 4;
    }

    contentItem: ColumnLayout {
        spacing: 14

        Caption {
            text: qsTr("Look")
        }

        RowLayout {
            spacing: 8
            uniformCellSizes: true

            Repeater {
                model: [["plain", qsTr("Plain")], ["box", qsTr("Box")], ["highlight", qsTr("Highlight")]]

                AbstractButton {
                    id: choice

                    required property var modelData
                    readonly property string name: modelData[0]
                    readonly property bool large: name === "highlight"

                    Layout.fillWidth: true
                    objectName: "look_" + name
                    focusPolicy: Qt.NoFocus
                    implicitHeight: 96
                    checked: dialog.look === name
                    Accessible.name: modelData[1]
                    onClicked: dialog.look = name

                    contentItem: Item {
                        Rectangle {
                            id: picture

                            width: parent.width
                            height: 70
                            radius: Theme.radius
                            border.width: choice.checked ? 2 : 1
                            border.color: choice.checked ? Theme.primary : Theme.input
                            gradient: Gradient {
                                GradientStop {
                                    position: 0
                                    color: "#5b7c99"
                                }
                                GradientStop {
                                    position: 1
                                    color: "#8a6f5a"
                                }
                            }

                            Rectangle {
                                visible: choice.name === "box"
                                anchors.centerIn: sample
                                width: sample.width + 12
                                height: sample.height + 6
                                radius: 5
                                color: "#b3000000"
                            }

                            Text {
                                id: sample

                                anchors.centerIn: parent
                                text: choice.large ? "THE <font color='#FFD60A'>WORD</font>" : qsTr("the words")
                                textFormat: choice.large ? Text.StyledText : Text.PlainText
                                color: "white"
                                style: choice.name === "box" ? Text.Normal : Text.Outline
                                styleColor: "black"
                                font.family: choice.large ? "Avenir Next" : "Helvetica Neue"
                                font.bold: true
                                font.pixelSize: choice.large ? 20 : 14
                            }
                        }

                        Caption {
                            anchors.top: picture.bottom
                            anchors.topMargin: 6
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: choice.modelData[1]
                            color: choice.checked ? Theme.text : Theme.muted
                        }
                    }
                }
            }
        }

        ValueSlider {
            id: words

            Layout.fillWidth: true
            label: qsTr("Words at a time")
            unit: ""
            from: 1
            to: 12
            onCommitted: wanted => value = wanted
        }

        RowLayout {
            visible: (dialog.facts.tracks ?? []).length > 1

            Caption {
                Layout.fillWidth: true
                text: qsTr("Speech of")
            }

            AppComboBox {
                Layout.preferredWidth: 180
                options: dialog.facts.tracks ?? []
                current: dialog.track
                onChosen: value => dialog.track = value
            }
        }

        Text {
            Layout.fillWidth: true
            text: (dialog.facts.exist ? qsTr("This replaces the present captions, also those you corrected.") + " " : "") + qsTr("Captions don't follow later cuts: make them last, or again.")
            color: dialog.facts.exist ? Theme.warning : Theme.muted
            font.pixelSize: Theme.normal
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8

            AppButton {
                text: qsTr("Cancel")
                outlined: true
                onClicked: dialog.close()
            }

            AppButton {
                objectName: "makeCaptions"
                text: qsTr("Make captions")
                primary: true
                enabled: dialog.facts.possible ?? false
                onClicked: {
                    dialog.session.makeCaptions(dialog.track, words.value, dialog.look);
                    dialog.close();
                }
            }
        }
    }
}
