pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The size of the project, and a list of others.
ColumnLayout {
    id: field

    required property EditorSession session
    readonly property int shorter: Math.min(session.canvasWidth, session.canvasHeight)
    readonly property var shapes: [["16:9", 16, 9], ["9:16", 9, 16], ["1:1", 1, 1], ["4:5", 4, 5]].map(shape => {
        const unit = shorter / Math.min(shape[1], shape[2]);
        return {
            name: shape[0],
            width: 2 * Math.round(unit * shape[1] / 2),
            height: 2 * Math.round(unit * shape[2] / 2)
        };
    })

    spacing: 5

    Caption {
        text: qsTr("Resolution")
    }

    AppButton {
        id: button

        objectName: "canvasSize"
        text: field.session.canvasWidth + " × " + field.session.canvasHeight
        iconName: "chevron-down"
        outlined: true
        enabled: !field.session.proposed
        Accessible.name: qsTr("Resolution: %1").arg(text)
        onClicked: menu.popup(button, 0, button.height + 2)
    }

    AppMenu {
        id: menu

        objectName: "canvasMenu"
        implicitWidth: 230

        Instantiator {
            model: field.shapes
            onObjectAdded: (index, item) => menu.insertAction(index, item)
            onObjectRemoved: (index, item) => menu.removeAction(item)

            delegate: Action {
                required property var modelData

                text: modelData.name + "   " + modelData.width + " × " + modelData.height
                enabled: field.session.canResize(modelData.width, modelData.height)
                onTriggered: field.session.resize(modelData.width, modelData.height)
            }
        }

        Action {
            text: qsTr("Other size…")
            onTriggered: other.open()
        }
    }

    AppDialog {
        id: other

        function side(input) {
            return input.acceptableInput ? Number(input.text) : 0;
        }

        readonly property int wantedWidth: side(widthField)
        readonly property int wantedHeight: side(heightField)

        title: qsTr("Size of the video")
        width: 340
        onAboutToShow: {
            widthField.text = field.session.canvasWidth;
            heightField.text = field.session.canvasHeight;
            fills.checked = true;
        }

        component Side: AppTextField {
            Layout.fillWidth: true
            validator: IntValidator {
                bottom: 16
                top: 3840
            }
        }

        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                spacing: 8

                Side {
                    id: widthField

                    objectName: "canvasWidthField"
                    Accessible.name: qsTr("Width")
                }

                Caption {
                    text: "×"
                }

                Side {
                    id: heightField

                    objectName: "canvasHeightField"
                    Accessible.name: qsTr("Height")
                }
            }

            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Enlarge the clips until they fill it")
                    color: Theme.text
                }

                AppSwitch {
                    id: fills

                    checked: true
                    Accessible.name: qsTr("Enlarge the clips until they fill it")
                }
            }

            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Even numbers, each at most 3840. At many frames per second the limit is lower.")
            }

            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8

                AppButton {
                    text: qsTr("Cancel")
                    outlined: true
                    onClicked: other.close()
                }

                AppButton {
                    objectName: "canvasApply"
                    text: qsTr("Change size")
                    primary: true
                    enabled: field.session.canResize(other.wantedWidth, other.wantedHeight)
                    onClicked: {
                        field.session.resize(other.wantedWidth, other.wantedHeight, fills.checked);
                        other.close();
                    }
                }
            }
        }
    }
}
