pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Facts and fields for the selected clip or text. Each change is one step to undo.
Flickable {
    id: inspector

    required property EditorSession session
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property int clips: item.clips ?? 0
    readonly property int texts: item.texts ?? 0
    readonly property bool several: clips + texts > 1

    contentHeight: column.implicitHeight + 32
    clip: true
    ScrollBar.vertical: ScrollBar {}

    component Fact: ColumnLayout {
        property alias label: name.text
        property alias value: value.text

        Layout.fillWidth: true
        spacing: 3

        Caption {
            id: name
        }

        Text {
            id: value

            Layout.fillWidth: true
            color: Theme.text
            font.pixelSize: 13
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
        }
    }

    component Title: Text {
        color: Theme.text
        font.pixelSize: Theme.large
        font.weight: Font.Medium
    }

    ColumnLayout {
        id: column

        x: 16
        y: 16
        width: inspector.width - 32
        spacing: 14

        // --- nothing selected ---
        Title {
            visible: !inspector.item.kind
            text: qsTr("Project")
        }

        Fact {
            visible: !inspector.item.kind
            label: qsTr("Resolution")
            value: inspector.session.canvasWidth + "×" + inspector.session.canvasHeight
        }

        Fact {
            visible: !inspector.item.kind
            label: qsTr("Frame rate")
            value: qsTr("%1 fps").arg(inspector.session.fps)
        }

        Caption {
            Layout.fillWidth: true
            visible: !inspector.item.kind
            wrapMode: Text.Wrap
            text: qsTr("Select a clip or text to edit its properties.")
        }

        // --- several ---
        Title {
            objectName: "severalSelected"
            visible: inspector.several
            text: inspector.texts === 0 ? qsTr("%1 clips").arg(inspector.clips) : inspector.clips === 0 ? qsTr("%1 texts").arg(inspector.texts) : qsTr("%1 items").arg(inspector.clips + inspector.texts)
        }

        Caption {
            Layout.fillWidth: true
            visible: inspector.several && inspector.texts === 0
            wrapMode: Text.Wrap
            text: qsTr("Shows the values of the clip selected last. A change applies to all of its kind.")
        }

        AppButton {
            visible: inspector.several && inspector.texts > 0
            text: qsTr("Delete")
            iconName: "trash-2"
            outlined: true
            enabled: !inspector.readOnly
            onClicked: inspector.session.deleteSelection(false)
        }

        // --- a clip, or clips ---
        ColumnLayout {
            Layout.fillWidth: true
            visible: inspector.item.kind === "clip" && inspector.texts === 0
            spacing: 14

            Title {
                visible: !inspector.several
                text: qsTr("Clip")
            }

            Fact {
                visible: !inspector.several
                label: qsTr("Source")
                value: inspector.item.name ?? ""
            }

            Fact {
                visible: !inspector.several
                label: qsTr("Source facts")
                value: inspector.item.facts ?? ""
            }

            TimeField {
                Layout.fillWidth: true
                visible: !inspector.several
                session: inspector.session
                label: qsTr("Timeline start")
                value: inspector.item.startMs ?? 0
                readOnly: inspector.readOnly
                onCommitted: ms => inspector.session.moveClip(ms)
            }

            RowLayout {
                visible: !inspector.several
                spacing: 12
                uniformCellSizes: true

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Source in")
                    value: inspector.item.inMs ?? 0
                    readOnly: inspector.readOnly
                    onCommitted: ms => inspector.session.trimClip("source_in_ms", ms, ripple.checked)
                }

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Source out")
                    value: inspector.item.outMs ?? 0
                    readOnly: inspector.readOnly
                    onCommitted: ms => inspector.session.trimClip("source_out_ms", ms, ripple.checked)
                }
            }

            RowLayout {
                visible: !inspector.several

                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Ripple later items when trimming")
                    color: Theme.text
                }

                AppSwitch {
                    id: ripple

                    checked: true
                    enabled: !inspector.readOnly
                    Accessible.name: qsTr("Ripple later items when trimming")
                }
            }

            Caption {
                visible: !inspector.several
                text: qsTr("On the timeline: %1 – %2").arg(inspector.session.formatShort(inspector.item.startMs ?? 0)).arg(inspector.session.formatShort(inspector.item.endMs ?? 0))
            }

            ClipProperties {
                Layout.fillWidth: true
                session: inspector.session
            }
        }

        // --- a text ---
        ColumnLayout {
            Layout.fillWidth: true
            visible: inspector.item.kind === "text" && !inspector.several
            spacing: 14

            Title {
                text: qsTr("Text")
            }

            ColumnLayout {
                spacing: 5

                Caption {
                    text: qsTr("Content")
                }

                TextArea {
                    id: content

                    readonly property string saved: inspector.item.text ?? ""
                    /// The text that is being edited; another may be selected when the focus goes.
                    property string itemId

                    function commit() {
                        const wanted = text.slice(0, 200);
                        if (itemId === inspector.item.id && wanted.trim() !== "" && wanted !== saved)
                            inspector.session.changeText({
                                text: wanted
                            });
                        text = saved;
                    }

                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(64, implicitHeight)
                    readOnly: inspector.readOnly
                    wrapMode: TextArea.Wrap
                    color: Theme.text
                    font.pixelSize: 13
                    selectByMouse: true
                    Accessible.name: qsTr("Content")
                    onSavedChanged: text = saved
                    Component.onCompleted: text = saved
                    onActiveFocusChanged: {
                        if (activeFocus)
                            itemId = inspector.item.id ?? "";
                        else
                            commit();
                    }
                    Keys.onEscapePressed: {
                        text = saved;
                        focus = false;
                    }

                    background: Rectangle {
                        radius: Theme.radius
                        color: Theme.card
                        border.color: content.activeFocus ? Theme.faint : Theme.input
                    }
                }
            }

            RowLayout {
                spacing: 12
                uniformCellSizes: true

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Start")
                    value: inspector.item.startMs ?? 0
                    readOnly: inspector.readOnly
                    onCommitted: ms => inspector.session.changeText({
                            timeline_start_ms: ms
                        })
                }

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Duration")
                    value: inspector.item.durationMs ?? 0
                    readOnly: inspector.readOnly
                    onCommitted: ms => inspector.session.changeText({
                            duration_ms: ms
                        })
                }
            }

            ValueSlider {
                Layout.fillWidth: true
                label: qsTr("Font size")
                unit: "px"
                from: 8
                to: 400
                stepSize: 2
                value: inspector.item.fontSize ?? 64
                readOnly: inspector.readOnly
                onCommitted: value => inspector.session.changeText({
                        style: {
                            font_size: value
                        }
                    })
            }

            ValueSlider {
                Layout.fillWidth: true
                label: qsTr("Opacity")
                session: inspector.session
                animates: "opacity_percent"
                onlyKeyframes: true
                value: inspector.item.opacityPercent ?? 100
                readOnly: inspector.readOnly
            }

            ValueSlider {
                Layout.fillWidth: true
                label: qsTr("Scale")
                session: inspector.session
                animates: "scale_percent"
                onlyKeyframes: true
                from: 10
                to: 400
                highest: 1000
                value: inspector.item.scalePercent ?? 100
                readOnly: inspector.readOnly
            }

            ColumnLayout {
                spacing: 5

                Caption {
                    text: qsTr("Position")
                }

                Segmented {
                    enabled: !inspector.readOnly
                    value: inspector.item.position
                    options: [
                        {
                            value: "top",
                            label: qsTr("Top")
                        },
                        {
                            value: "center",
                            label: qsTr("Center")
                        },
                        {
                            value: "bottom",
                            label: qsTr("Bottom")
                        }
                    ]
                    onChosen: value => inspector.session.changeText({
                            style: {
                                position: value
                            }
                        })
                }
            }

            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Color")
                }

                Rectangle {
                    Layout.preferredWidth: 46
                    Layout.preferredHeight: 24
                    radius: 5
                    color: inspector.item.color ?? "white"
                    border.color: Theme.input
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Color")

                    TapHandler {
                        enabled: !inspector.readOnly
                        onTapped: {
                            colours.selectedColor = parent.color;
                            colours.open();
                        }
                    }
                }
            }

            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Background box")
                }

                AppSwitch {
                    checked: inspector.item.background ?? false
                    enabled: !inspector.readOnly
                    Accessible.name: qsTr("Background box")
                    onToggled: {
                        inspector.session.changeText({
                            style: {
                                background: checked
                            }
                        });
                        checked = Qt.binding(() => inspector.item.background ?? false);
                    }
                }
            }
        }
    }

    ColorDialog {
        id: colours

        onAccepted: inspector.session.changeText({
            style: {
                color: selectedColor.toString().toUpperCase()
            }
        })
    }
}
