import QtQuick
import QtQuick.Layouts

// Settings row: label, a row of large colour squares and a «Палітра» button that opens a full
// palette (12 hues × 6 shades + greys). The chosen colour is framed; a colour from the palette
// is shown as its code.
ColumnLayout {
    id: row
    property string label
    property var    colors: []
    property var    names: []          // shown next to the label for the chosen colour
    property string current            // "#rrggbb"
    signal picked(string color)

    property bool _open: false

    spacing: 6
    Layout.fillWidth: true

    function _same(a, b) { return String(a).toLowerCase() === String(b).toLowerCase() }
    readonly property int _sel: {
        for (let i = 0; i < row.colors.length; i++) {
            if (row._same(row.colors[i], row.current)) return i
        }
        return -1
    }

    // Palette: rows of shades for 12 hues, then a grey ramp
    readonly property var _palette: {
        const out = []
        const shades = [[1.0, 0.85], [1.0, 0.72], [0.9, 0.58], [0.85, 0.45], [0.8, 0.32], [0.7, 0.2]]
        for (const sh of shades) {
            for (let hue = 0; hue < 12; hue++) {
                out.push(Qt.hsla(hue / 12, sh[0], sh[1], 1).toString())
            }
        }
        for (let g = 0; g < 12; g++) {
            const v = Math.round(255 * g / 11).toString(16).padStart(2, "0")
            out.push("#" + v + v + v)
        }
        return out
    }

    RowLayout {
        Layout.fillWidth: true
        Text { Layout.fillWidth: true; text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
        Text {
            text: row._sel >= 0 && row.names.length > row._sel ? row.names[row._sel] : String(row.current).toUpperCase()
            color: Theme.d("#c9ced3"); font.pixelSize: 14
        }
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
        Rectangle {   // palette toggle; framed when the current colour is not one of the squares
            width: 112; height: 40; radius: 6
            color: paletteArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c")
            border.width: row._sel < 0 ? 4 : 1
            border.color: row._sel < 0 ? Theme.d("#ffffff") : Theme.d("#5b5f63")
            Row {
                anchors.centerIn: parent
                spacing: 6
                Rectangle { width: 16; height: 16; radius: 8; color: row.current; border.color: Theme.d("#8a8f94"); anchors.verticalCenter: parent.verticalCenter }
                Text { text: qsTr("Палітра") + (row._open ? " ▲" : " ▼"); color: Theme.d("#ffffff"); font.pixelSize: 14; anchors.verticalCenter: parent.verticalCenter }
            }
            MouseArea { id: paletteArea; anchors.fill: parent; onClicked: row._open = !row._open }
        }
    }
    Grid {
        visible: row._open
        columns: 12
        spacing: 4
        Repeater {
            model: row._open ? row._palette : []
            Rectangle {
                width: 44; height: 34; radius: 4
                color: modelData
                border.width: row._same(modelData, row.current) ? 4 : 1
                border.color: row._same(modelData, row.current) ? Theme.d("#ffffff") : Theme.d("#3a3f44")
                MouseArea { anchors.fill: parent; onClicked: row.picked(modelData) }
            }
        }
    }
}
