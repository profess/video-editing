import QtQuick
import QtQuick.Controls.impl

IconImage {
    property string glyph

    source: glyph ? "qrc:/qt/qml/Editor/icons/" + glyph + ".svg" : ""
    sourceSize: Qt.size(14, 14)
    color: Theme.muted
}
