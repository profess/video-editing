pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Facts and fields for the selected clip, text or shape. Each change is one step to undo.
Flickable {
    id: inspector

    required property EditorSession session
    required property MadeFilesMaker maker
    readonly property var item: session.selection
    readonly property bool readOnly: session.proposed
    readonly property int clips: item.clips ?? 0
    readonly property int texts: item.texts ?? 0
    readonly property int shapes: item.shapes ?? 0
    readonly property bool several: clips + texts + shapes > 1
    /// All that are selected are of the kind of the last one.
    readonly property bool alike: (clips > 0) + (texts > 0) + (shapes > 0) === 1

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

        CanvasSize {
            visible: !inspector.item.kind
            session: inspector.session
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
            text: qsTr("Select a clip, text or shape to edit its properties.")
        }

        // --- several ---
        Title {
            objectName: "severalSelected"
            visible: inspector.several
            text: {
                if (!inspector.alike)
                    return qsTr("%1 items").arg(inspector.clips + inspector.texts + inspector.shapes);
                if (inspector.clips > 0)
                    return qsTr("%1 clips").arg(inspector.clips);
                return inspector.texts > 0 ? qsTr("%1 texts").arg(inspector.texts) : qsTr("%1 shapes").arg(inspector.shapes);
            }
        }

        Caption {
            Layout.fillWidth: true
            visible: inspector.several && inspector.alike
            wrapMode: Text.Wrap
            text: inspector.clips > 0 ? qsTr("Shows the values of the clip selected last. A change applies to all of its kind.") : inspector.texts > 0 ? qsTr("Shows the look of the text selected last. A change applies to all.") : qsTr("Shows the look of the shape selected last. A change applies to all.")
        }

        AppButton {
            visible: inspector.several && inspector.texts + inspector.shapes > 0
            text: qsTr("Delete")
            iconName: "trash-2"
            outlined: true
            enabled: !inspector.readOnly
            onClicked: inspector.session.deleteSelection(false)
        }

        // --- a clip, or clips ---
        ColumnLayout {
            Layout.fillWidth: true
            visible: inspector.item.kind === "clip" && inspector.alike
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
                visible: !inspector.several && !(inspector.item.still ?? false)
                spacing: 12
                uniformCellSizes: true

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Source in")
                    value: inspector.item.inMs ?? 0
                    // They can't say which part of a changing speed to keep.
                    readOnly: inspector.readOnly || (inspector.item.speeds ?? []).length > 0
                    onCommitted: ms => inspector.session.trimClip("source_in_ms", ms, ripple.checked)
                }

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Source out")
                    value: inspector.item.outMs ?? 0
                    readOnly: inspector.readOnly || (inspector.item.speeds ?? []).length > 0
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
                maker: inspector.maker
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
        }

        // --- the look of a text, or of several ---
        TextProperties {
            Layout.fillWidth: true
            visible: inspector.item.kind === "text" && inspector.alike
            session: inspector.session
        }

        // --- a shape ---
        ColumnLayout {
            Layout.fillWidth: true
            visible: inspector.item.kind === "shape" && !inspector.several
            spacing: 14

            Title {
                text: qsTr("Shape")
            }

            AppComboBox {
                Layout.fillWidth: true
                enabled: !inspector.readOnly
                Accessible.name: qsTr("Shape")
                current: inspector.item.shape
                options: [["rectangle", qsTr("Rectangle")], ["ellipse", qsTr("Ellipse")], ["triangle", qsTr("Triangle")], ["star", qsTr("Star")], ["arrow", qsTr("Arrow")]].map(shape => ({
                            value: shape[0],
                            label: shape[1]
                        }))
                onChosen: value => inspector.session.changeShape({
                        shape: value
                    })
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
                    onCommitted: ms => inspector.session.changeShape({
                            timeline_start_ms: ms
                        })
                }

                TimeField {
                    Layout.fillWidth: true
                    session: inspector.session
                    label: qsTr("Duration")
                    value: inspector.item.durationMs ?? 0
                    readOnly: inspector.readOnly
                    onCommitted: ms => inspector.session.changeShape({
                            duration_ms: ms
                        })
                }
            }
        }

        // --- the look of a shape, or of several ---
        ShapeProperties {
            Layout.fillWidth: true
            visible: inspector.item.kind === "shape" && inspector.alike
            session: inspector.session
        }
    }
}
