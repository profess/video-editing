pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The conversation with the agent.
Item {
    id: panel

    required property AgentController agent
    required property EditorSession session
    readonly property bool blocked: !agent.plan && session.proposed

    signal settingsRequested

    function submit() {
        if (agent.send(request.text))
            request.clear();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 6

            AppButton {
                objectName: "briefButton"
                Layout.fillWidth: true
                text: briefBox.visible ? qsTr("Brief") : panel.session.brief !== "" ? qsTr("Brief: %1").arg(panel.session.brief.replace(/\s+/g, " ").slice(0, 40)) : qsTr("Brief: what is this video for?")
                tip: qsTr("Sent to the agent with every request")
                outlined: true
                onClicked: {
                    briefBox.visible = !briefBox.visible;
                    if (briefBox.visible)
                        briefBox.forceActiveFocus();
                }
            }

            AppTextArea {
                id: briefBox

                objectName: "brief"
                Layout.fillWidth: true
                visible: false
                maximumLength: 1000
                placeholderText: qsTr("Audience, length, style, pacing")
                text: panel.session.brief
                onActiveFocusChanged: if (!activeFocus)
                    panel.session.setBrief(text)
                // Hiding it does not take the focus away.
                onVisibleChanged: if (!visible)
                    panel.session.setBrief(text)
                onSubmitted: visible = false
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        Flickable {
            id: scroll

            property bool follow: true

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: conversation.implicitHeight + 24
            ScrollBar.vertical: ScrollBar {}
            onMovementEnded: follow = atYEnd
            onContentHeightChanged: if (follow)
                contentY = Math.max(0, contentHeight - height)

            Column {
                id: conversation

                x: 12
                y: 12
                width: scroll.width - 24
                spacing: 14

                Column {
                    width: parent.width
                    visible: turns.count === 0
                    spacing: 10

                    Row {
                        spacing: 8

                        Icon {
                            glyph: "bot"
                            color: Theme.agent
                        }

                        Text {
                            text: qsTr("Edit with natural language")
                            color: Theme.text
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                    }

                    Caption {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Describe a change. In Normal mode the agent edits the timeline and you can undo it in one step; in Plan mode it proposes the edit for you to review first.")
                    }

                    Repeater {
                        model: [qsTr("Trim the first 5 seconds"), qsTr("Remove everything between 0:10 and 0:20"), qsTr("Add a title that says 'Intro' for the first 3 seconds")]

                        AppButton {
                            required property string modelData

                            width: Math.min(implicitWidth, conversation.width)
                            text: modelData
                            outlined: true
                            onClicked: {
                                request.text = modelData;
                                request.forceActiveFocus();
                            }
                        }
                    }
                }

                Repeater {
                    id: turns

                    model: panel.agent.turns

                    AgentTurn {
                        width: conversation.width
                        agent: panel.agent
                        session: panel.session
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            visible: !panel.agent.available
            spacing: 8

            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The agent needs an API key for a language model. Everything else works without one.")
            }

            AppButton {
                text: qsTr("Open Settings…")
                iconName: "settings"
                outlined: true
                onClicked: panel.settingsRequested()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            visible: panel.agent.available
            spacing: 8

            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(140, Math.max(66, request.implicitHeight))

                AppTextArea {
                    id: request

                    objectName: "agentRequest"
                    placeholderText: qsTr("e.g. Cut the first 5 seconds and add a title")
                    frame: panel.agent.plan ? Theme.proposal : activeFocus ? Theme.faint : Theme.input
                    onSubmitted: panel.submit()
                    // Here only: elsewhere Shift+Tab moves the focus back.
                    Keys.onBacktabPressed: panel.agent.plan = !panel.agent.plan
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Segmented {
                    value: panel.agent.plan
                    options: [
                        {
                            value: false,
                            label: qsTr("Normal")
                        },
                        {
                            value: true,
                            label: qsTr("Plan")
                        }
                    ]
                    onChosen: value => panel.agent.plan = value
                }

                Item {
                    Layout.fillWidth: true
                }

                AppButton {
                    text: panel.agent.plan ? qsTr("Propose") : qsTr("Send")
                    iconName: "send"
                    primary: true
                    enabled: request.text.trim() !== "" && !panel.agent.busy && !panel.blocked
                    onClicked: panel.submit()
                }
            }

            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: panel.blocked ? qsTr("Switch to Current to send a Normal request.") : qsTr("⇧Tab switches the mode · ⌘Return sends")
            }
        }
    }
}
