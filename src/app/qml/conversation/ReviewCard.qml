pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The open proposal: compare it with the project, then apply, revise or discard it.
Rectangle {
    id: card

    required property AgentController agent
    required property EditorSession session
    required property var turn
    readonly property bool current: turn.status === "current"
    property bool revising: false

    function sendFeedback() {
        if (agent.revise(feedback.text)) {
            feedback.clear();
            revising = false;
        }
    }

    implicitHeight: content.implicitHeight + 24
    radius: 8
    color: Theme.card
    border.color: Qt.alpha(Theme.proposal, 0.6)
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Proposal review")

    ColumnLayout {
        id: content

        x: 12
        y: 12
        width: parent.width - 24
        spacing: 10

        RowLayout {
            spacing: 6

            Badge {
                text: qsTr("Proposal")
                tint: Theme.proposal
            }

            Badge {
                visible: card.turn.status === "outOfDate"
                text: qsTr("Out of date")
                tint: Theme.warning
            }
        }

        Text {
            Layout.fillWidth: true
            text: card.turn.reply
            color: Theme.text
            font.pixelSize: 13
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }

        Caption {
            Layout.fillWidth: true
            visible: !card.current
            wrapMode: Text.Wrap
            color: card.turn.status === "broken" ? Theme.destructive : Theme.muted
            text: card.turn.status === "broken" ? qsTr("This proposal can't be applied.") : qsTr("The project changed after this proposal was made, so it can't be applied. Re-run or revise it.")
        }

        Segmented {
            enabled: card.current && !card.agent.editing
            opacity: enabled ? 1 : 0.4
            value: card.session.proposed
            options: [
                {
                    value: false,
                    label: qsTr("Current")
                },
                {
                    value: true,
                    label: qsTr("Proposed")
                }
            ]
            onChosen: value => card.agent.showProposed(value)
        }

        Column {
            Layout.fillWidth: true
            visible: card.turn.changes.length > 0
            spacing: 5

            Repeater {
                model: card.turn.changes

                RowLayout {
                    id: change

                    required property var modelData

                    width: parent.width
                    spacing: 6

                    Badge {
                        Layout.alignment: Qt.AlignTop
                        text: change.modelData.kind
                    }

                    Text {
                        Layout.fillWidth: true
                        text: change.modelData.text
                        color: Theme.text
                        font.pixelSize: Theme.normal
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                }
            }
        }

        OperationList {
            Layout.fillWidth: true
            operations: card.turn.operations
        }

        IssueList {
            Layout.fillWidth: true
            session: card.session
            issues: card.turn.issues
        }

        TokenCount {
            Layout.fillWidth: true
            visible: tokens > 0
            tokens: card.turn.tokens
            details: card.turn.tokenDetails
        }

        AppTextArea {
            id: feedback

            Layout.fillWidth: true
            visible: card.revising
            placeholderText: qsTr("e.g. Keep the pause after the joke")
            onSubmitted: card.sendFeedback()
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6

            AppButton {
                visible: card.revising
                text: qsTr("Send")
                primary: true
                enabled: feedback.text.trim() !== "" && !card.agent.busy
                onClicked: card.sendFeedback()
            }

            AppButton {
                visible: card.revising
                text: qsTr("Cancel")
                onClicked: card.revising = false
            }

            AppButton {
                visible: !card.revising
                text: qsTr("Apply")
                iconName: "check"
                primary: true
                enabled: card.current && !card.turn.followedUp
                onClicked: card.agent.apply()
            }

            AppButton {
                visible: !card.revising
                text: qsTr("Revise")
                iconName: "message-square"
                outlined: true
                enabled: !card.agent.busy
                onClicked: {
                    card.revising = true;
                    feedback.forceActiveFocus();
                }
            }

            AppButton {
                visible: !card.revising && !card.current
                text: qsTr("Re-run")
                iconName: "refresh-cw"
                outlined: true
                enabled: !card.agent.busy
                onClicked: card.agent.again(card.turn.id)
            }

            AppButton {
                visible: !card.revising
                text: qsTr("Discard")
                iconName: "x"
                onClicked: card.agent.discard()
            }
        }
    }
}
