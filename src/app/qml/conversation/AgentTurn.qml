pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One request to the agent, and its answer.
ColumnLayout {
    id: item

    required property AgentController agent
    required property EditorSession session
    required property var turn
    readonly property bool undone: turn.status === "undone"
    readonly property bool proposal: ["current", "outOfDate", "broken"].includes(turn.status)

    spacing: 6

    Caption {
        Layout.alignment: Qt.AlignRight
        visible: item.turn.plan
        text: item.turn.revision ? qsTr("Plan · revision") : qsTr("Plan")
    }

    Rectangle {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: item.width - 24
        implicitWidth: Math.min(measure.implicitWidth, item.width - 48) + 24
        implicitHeight: prompt.implicitHeight + 16
        radius: 8
        color: Theme.primary

        Text {
            id: prompt

            x: 12
            y: 8
            width: parent.width - 24
            text: item.turn.prompt
            color: Theme.primaryText
            font.pixelSize: 13
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }

        Text {
            id: measure

            visible: false
            text: prompt.text
            font: prompt.font
            textFormat: Text.PlainText
        }
    }

    Loader {
        Layout.fillWidth: true
        active: item.turn.open && item.proposal
        visible: active

        sourceComponent: ReviewCard {
            agent: item.agent
            session: item.session
            turn: item.turn
        }
    }

    Rectangle {
        Layout.fillWidth: true
        visible: !(item.turn.open && item.proposal)
        implicitHeight: answer.implicitHeight + 24
        radius: 8
        color: Theme.card
        border.color: Theme.border

        ColumnLayout {
            id: answer

            x: 12
            y: 12
            width: parent.width - 24
            spacing: 8

            RowLayout {
                visible: item.turn.state === "running"
                spacing: 8

                BusyIndicator {
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 18
                    implicitHeight: 18
                    padding: 0
                    running: visible
                    palette.dark: Theme.muted
                }

                ColumnLayout {
                    spacing: 2

                    Text {
                        Layout.fillWidth: true
                        text: item.agent.activity || qsTr("Thinking…")
                        color: Theme.text
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }

                    TokenCount {
                        Layout.fillWidth: true
                        before: qsTr("%1 s").arg(item.agent.elapsedSeconds) + (tokens > 0 ? " · " : "")
                        tokens: item.agent.tokens
                    }

                    Caption {
                        Layout.fillWidth: true
                        visible: item.turn.plan
                        wrapMode: Text.Wrap
                        text: qsTr("You can keep editing; edits made now will mark the proposal out of date.")
                    }
                }

                AppButton {
                    Layout.alignment: Qt.AlignTop
                    iconName: "square"
                    tip: qsTr("Stop")
                    onClicked: item.agent.stop()
                }
            }

            Badge {
                visible: text !== ""
                text: item.undone ? qsTr("Undone") : item.turn.status === "applied" ? qsTr("Applied") : item.turn.status === "outOfDate" ? qsTr("Out of date") : ""
                tint: item.turn.status === "outOfDate" ? Theme.warning : Theme.muted
            }

            Text {
                Layout.fillWidth: true
                visible: item.turn.state !== "running"
                text: item.turn.reply
                color: item.turn.state === "failed" ? Theme.destructive : item.undone ? Theme.muted : Theme.text
                font.pixelSize: 13
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            OperationList {
                Layout.fillWidth: true
                operations: item.turn.operations
                struck: item.undone
            }

            IssueList {
                Layout.fillWidth: true
                visible: issues.length > 0 && !item.undone
                session: item.session
                issues: item.turn.issues
            }

            TokenCount {
                Layout.fillWidth: true
                visible: tokens > 0
                tokens: item.turn.tokens
                details: item.turn.tokenDetails
            }

            Flow {
                Layout.fillWidth: true
                visible: reviewButton.visible || againButton.visible || undoButton.visible
                spacing: 6

                AppButton {
                    id: reviewButton

                    visible: item.proposal
                    text: qsTr("Review")
                    iconName: "eye"
                    outlined: true
                    onClicked: item.agent.openReview(item.turn.id)
                }

                AppButton {
                    id: againButton

                    visible: item.turn.state === "failed" || item.turn.status === "outOfDate"
                    text: item.turn.state === "failed" ? qsTr("Retry") : qsTr("Re-run")
                    iconName: "refresh-cw"
                    outlined: true
                    enabled: !item.agent.busy && (item.turn.plan || !item.session.proposed)
                    onClicked: item.agent.again(item.turn.id)
                }

                AppButton {
                    id: undoButton

                    visible: item.turn.canUndo
                    text: qsTr("Undo agent edit")
                    iconName: "undo-2"
                    outlined: true
                    enabled: !item.session.proposed
                    onClicked: item.agent.undo(item.turn.id)
                }
            }
        }
    }
}
