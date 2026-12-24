import QtQuick
import QtQuick.Layouts

// Settings row with a fixed set of choices: one large button per choice (glove-friendly).
ColumnLayout {
    id: row
    property string label
    property var    choices: []
    property int    current: 0
    property var    swatches: []     // optional colour per choice, drawn as a dot before its name
    signal picked(int index)

    spacing: 6
    Layout.fillWidth: true

    Text { Layout.fillWidth: true; text: row.label; color: "#e8e8e8"; font.pixelSize: 15; wrapMode: Text.WordWrap }
    RowLayout {
        spacing: 8
        Layout.fillWidth: true
        Repeater {
            model: row.choices
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 6
                color: index === row.current ? "#2563eb" : (ma.pressed ? "#3a3f44" : "#24282c")
                border.color: index === row.current ? "#2563eb" : "#5b5f63"
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        visible: row.swatches.length > index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14; radius: 7
                        color: visible ? row.swatches[index] : "transparent"
                        border.color: "#8a8f94"; border.width: 1
                    }
                    Text { text: modelData; color: "#ffffff"; font.pixelSize: 14; font.bold: index === row.current }
                }
                MouseArea { id: ma; anchors.fill: parent; onClicked: row.picked(index) }
            }
        }
    }
}
