import QtQuick
import QtQuick.Layouts

AppDialog {
    id: dialog

    property var size: ({
            width: 1920,
            height: 1080
        })
    property int fps: 60

    title: qsTr("New project")
    width: 420

    contentItem: ColumnLayout {
        spacing: 8

        Caption {
            text: qsTr("Size")
        }

        Segmented {
            value: dialog.size.width + "x" + dialog.size.height
            options: [
                {
                    value: "1920x1080",
                    label: "1920 × 1080"
                },
                {
                    value: "1280x720",
                    label: "1280 × 720"
                },
                {
                    value: "1080x1920",
                    label: qsTr("1080 × 1920, upright")
                }
            ]
            onChosen: value => {
                const [width, height] = value.split("x").map(Number);
                dialog.size = {
                    width: width,
                    height: height
                };
            }
        }

        Caption {
            Layout.topMargin: 8
            text: qsTr("Frames per second")
        }

        Segmented {
            value: dialog.fps
            options: [24, 30, 60, 120].map(fps => ({
                        value: fps,
                        label: String(fps)
                    }))
            onChosen: value => dialog.fps = value
        }

        RowLayout {
            Layout.topMargin: 14
            Layout.alignment: Qt.AlignRight
            spacing: 8

            AppButton {
                text: qsTr("Cancel")
                outlined: true
                onClicked: dialog.reject()
            }

            AppButton {
                text: qsTr("Choose name and place…")
                primary: true
                onClicked: dialog.accept()
            }
        }
    }
}
