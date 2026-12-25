import QtQuick

Rectangle {
    id: badge

    property alias text: label.text
    property color tint: Theme.muted

    implicitWidth: label.implicitWidth + 12
    implicitHeight: 17
    radius: 4
    color: "transparent"
    border.color: Qt.alpha(tint, 0.5)

    Text {
        id: label

        anchors.centerIn: parent
        color: badge.tint
        font.pixelSize: 10
        font.weight: Font.Medium
    }
}
