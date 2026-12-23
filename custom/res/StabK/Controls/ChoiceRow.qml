import QtQuick
import QtQuick.Layouts

// Settings row with a fixed set of choices: one large button per choice (glove-friendly).
ColumnLayout {
    id: row
    property string label
    property var    choices: []
    property int    current: 0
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
                Text { anchors.centerIn: parent; text: modelData; color: "#ffffff"; font.pixelSize: 14; font.bold: index === row.current }
                MouseArea { id: ma; anchors.fill: parent; onClicked: row.picked(index) }
            }
        }
    }
}
