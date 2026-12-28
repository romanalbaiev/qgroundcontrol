import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings row with a text field: addresses and other values that are not numbers.
// The value is handed over when editing finishes, so a half-typed address is not applied.
ColumnLayout {
    id: row

    property string label
    property string value
    property string placeholder
    property string hint
    property int    inputHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
    signal changed(string v)

    spacing: 4
    Layout.fillWidth: true

    Text {
        Layout.fillWidth: true
        text: row.label
        color: Theme.d("#e8e8e8")
        font.pixelSize: 15
        wrapMode: Text.WordWrap
    }
    TextField {
        id: field
        Layout.fillWidth: true
        Layout.preferredHeight: 44
        font.pixelSize: 17
        color: "#ffffff"
        selectByMouse: true
        placeholderText: row.placeholder
        inputMethodHints: row.inputHints
        text: row.value
        background: Rectangle {
            color: Theme.d("#24282c")
            border.color: field.activeFocus ? Theme.d("#4fc3f7") : Theme.d("#5b5f63")
            radius: 6
        }
        onEditingFinished: if (text !== row.value) row.changed(text)
    }
    Text {
        visible: row.hint !== ""
        Layout.fillWidth: true
        text: row.hint
        color: Theme.d("#c9ced3")
        font.pixelSize: 13
        wrapMode: Text.WordWrap
    }
}
