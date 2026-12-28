import QtQuick

// "ВИС 120.4 м" style value of the bottom bar
Row {
    id: v
    property real   s: 1
    property string label
    property string value
    property string unit
    property color  valueColor: Theme.c("#ffffff")
    spacing: 6 * s
    Text { text: v.label; color: Theme.c("#c9ced3"); font.pixelSize: 19 * v.s; anchors.baseline: big.baseline }
    Text { id: big; text: v.value; color: v.valueColor; font.pixelSize: 36 * v.s; font.bold: true }
    Text { text: v.unit; color: Theme.c("#c9ced3"); font.pixelSize: 19 * v.s; anchors.baseline: big.baseline }
}
