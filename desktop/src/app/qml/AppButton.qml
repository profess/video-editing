import QtQuick
import QtQuick.Controls.Basic

// A button with an icon, a text or both. `tip` is what it does, for icons.
Button {
    id: control

    property string iconName
    property string tip
    property bool primary: false
    property bool outlined: false
    property color tint: primary ? Theme.primaryText : Theme.text

    focusPolicy: Qt.NoFocus
    implicitHeight: 28
    implicitWidth: text === "" ? 28 : implicitContentWidth + 20
    padding: 0
    opacity: enabled ? 1 : 0.4
    font.pixelSize: Theme.normal
    icon.source: iconName ? "qrc:/qt/qml/Editor/icons/" + iconName + ".svg" : ""
    icon.width: 15
    icon.height: 15
    icon.color: tint
    palette.buttonText: tint
    palette.brightText: tint
    spacing: 6
    Accessible.name: text || tip

    ToolTip.visible: hovered && tip !== ""
    ToolTip.delay: 500
    ToolTip.text: tip

    background: Rectangle {
        radius: Theme.radius
        color: {
            if (control.primary)
                return control.down ? "#c8c8c8" : control.hovered ? "#d4d4d4" : Theme.primary;
            if (control.checked)
                return Theme.input;
            return control.down ? Theme.input : control.hovered ? Theme.hover : "transparent";
        }
        border.width: control.outlined ? 1 : 0
        border.color: Theme.input
    }
}
