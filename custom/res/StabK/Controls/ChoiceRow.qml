import QtQuick
import QtQuick.Layouts

// Settings row with a fixed set of choices: one large button per choice (glove-friendly).
ColumnLayout {
    id: row
    property string label
    property var    choices: []
    property int    current: 0
    property var    swatches: []     // optional colour per choice, drawn as a dot before its name
    property int    columns: choices.length   // buttons per line
    signal picked(int index)

    spacing: 6
    Layout.fillWidth: true

    Text { Layout.fillWidth: true; text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
    GridLayout {
        columns: Math.max(1, row.columns)
        columnSpacing: 8
        rowSpacing: 8
        Layout.fillWidth: true
        Repeater {
            model: row.choices
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 6
                color: index === row.current ? Theme.d("#2563eb") : (ma.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c"))
                border.color: index === row.current ? Theme.d("#2563eb") : Theme.d("#5b5f63")
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        visible: row.swatches.length > index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14; radius: 7
                        color: visible ? row.swatches[index] : "transparent"
                        border.color: Theme.d("#8a8f94"); border.width: 1
                    }
                    Text { text: modelData; color: Theme.d("#ffffff"); font.pixelSize: 14; font.bold: index === row.current }
                }
                MouseArea { id: ma; anchors.fill: parent; onClicked: row.picked(index) }
            }
        }
    }
}
