import QtQuick
import QtQuick.Controls.Basic

// A box for a few lines. ⌘Return submits.
TextArea {
    id: area

    property int maximumLength: 2000
    property color frame: activeFocus ? Theme.faint : Theme.input

    signal submitted

    color: Theme.text
    placeholderTextColor: Theme.faint
    font.pixelSize: 13
    padding: 8
    wrapMode: TextEdit.Wrap
    textFormat: TextEdit.PlainText
    selectByMouse: true
    Accessible.name: placeholderText
    onTextChanged: if (length > maximumLength)
        remove(maximumLength, length)
    Keys.onPressed: event => {
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && event.modifiers & Qt.ControlModifier) {
            event.accepted = true;
            submitted();
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: Theme.card
        border.color: area.frame
    }
}
