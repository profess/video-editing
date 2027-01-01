pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// One of many choices. `options` is a list of { value, label }, and may have a `font` for each.
ComboBox {
    id: control

    property var options: []
    /// The value that is chosen now.
    property var current

    signal chosen(var value)

    function show() {
        currentIndex = options.findIndex(option => option.value === current);
    }

    model: options
    textRole: "label"
    focusPolicy: Qt.NoFocus
    implicitHeight: 28
    opacity: enabled ? 1 : 0.4
    font.pixelSize: Theme.normal
    palette.buttonText: Theme.text
    palette.dark: Theme.muted
    onCurrentChanged: show()
    Component.onCompleted: show()
    onActivated: index => {
        const wanted = options[index].value;
        if (wanted !== current)
            chosen(wanted);
        show();  // the edit may have been refused
    }

    contentItem: Text {
        leftPadding: 10
        text: control.displayText
        color: Theme.text
        font.pixelSize: Theme.normal
        font.family: control.options[control.currentIndex]?.font ?? control.font.family
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }

    indicator: Icon {
        x: control.width - width - 8
        anchors.verticalCenter: parent.verticalCenter
        glyph: "chevron-down"
        color: Theme.muted
    }

    background: Rectangle {
        implicitWidth: 120
        radius: Theme.radius
        color: control.hovered ? Theme.hover : Theme.card
        border.color: Theme.input
    }

    delegate: ItemDelegate {
        id: option

        required property var modelData
        required property int index

        width: ListView.view.width
        height: 28
        highlighted: control.highlightedIndex === index

        contentItem: Text {
            text: option.modelData.label
            color: Theme.text
            font.pixelSize: 13
            font.family: option.modelData.font ?? control.font.family
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }

        background: Rectangle {
            radius: 5
            color: option.highlighted ? Theme.hover : "transparent"
        }
    }

    popup: Popup {
        y: control.height + 2
        width: control.width
        height: Math.min(contentItem.implicitHeight + 8, 360)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
        }

        background: Rectangle {
            color: Theme.popover
            radius: 8
            border.color: Theme.input
        }
    }
}
