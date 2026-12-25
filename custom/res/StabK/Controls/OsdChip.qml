import QtQuick

// Chip of the top bar (board B/D)
Rectangle {
    id: chip
    property real   s: 1
    property alias  text: lbl.text
    property color  dot: "transparent"
    property color  textColor: Theme.c("#f4f4f4")
    height:         44 * s
    width:          row.width + 28 * s
    radius:         8 * s
    color:          Theme.b("#191c1f")
    Row {
        id:                 row
        anchors.centerIn:   parent
        spacing:            8 * chip.s
        Rectangle {
            visible:                chip.dot != Qt.color("transparent")
            width:                  11 * chip.s; height: width; radius: width / 2
            color:                  chip.dot
            anchors.verticalCenter: parent.verticalCenter
        }
        Text { id: lbl; color: chip.textColor; font.pixelSize: 21 * chip.s; font.bold: true }
    }
}
