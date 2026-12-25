import QtQuick
import QtQuick.Layouts

AppDialog {
    id: dialog

    property string text
    property string action

    width: 380

    contentItem: Text {
        text: dialog.text
        color: Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        topPadding: 4
    }

    footer: Item {
        implicitHeight: 52

        RowLayout {
            anchors.right: parent.right
            anchors.rightMargin: 20
            spacing: 8

            AppButton {
                text: qsTr("Cancel")
                outlined: true
                onClicked: dialog.reject()
            }

            AppButton {
                text: dialog.action
                primary: true
                onClicked: dialog.accept()
            }
        }
    }
}
