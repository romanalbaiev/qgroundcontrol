import QtQuick
import QtQuick.Layouts

// Settings row: label and a row of large colour squares; the chosen one is framed.
ColumnLayout {
    id: row
    property string label
    property var    colors: []
    property var    names: []          // shown under the label for the chosen colour
    property string current            // "#rrggbb"
    signal picked(string color)

    spacing: 6
    Layout.fillWidth: true

    readonly property int _sel: {
        const c = String(row.current).toLowerCase()
        for (let i = 0; i < row.colors.length; i++) {
            if (String(row.colors[i]).toLowerCase() === c) return i
        }
        return -1
    }

    RowLayout {
        Layout.fillWidth: true
        Text { Layout.fillWidth: true; text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
        Text { text: row._sel >= 0 && row.names.length > row._sel ? row.names[row._sel] : ""; color: Theme.d("#c9ced3"); font.pixelSize: 14 }
    }
    Row {
        spacing: 8
        Repeater {
            model: row.colors
            Rectangle {
                width: 52; height: 40; radius: 6
                color: modelData
                border.width: index === row._sel ? 4 : 1
                border.color: index === row._sel ? Theme.d("#ffffff") : Theme.d("#8a8f94")
                MouseArea { anchors.fill: parent; onClicked: row.picked(modelData) }
            }
        }
    }
}
