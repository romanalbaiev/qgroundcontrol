import QtQuick
import QtQuick.Layouts

// Settings row with a slider: label and value on top, a wide track with a large knob below
// (drag or tap anywhere on the track; glove-friendly). Emits moved(v) while dragging.
ColumnLayout {
    id: row
    property string label
    property real   value: 0
    property real   min: 0
    property real   max: 100
    property real   step: 1
    property string units
    signal moved(real v)

    spacing: 4
    Layout.fillWidth: true

    RowLayout {
        Layout.fillWidth: true
        Text { Layout.fillWidth: true; text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
        Text { text: Math.round(row.value) + (row.units ? " " + row.units : ""); color: Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true }
    }
    Item {
        id: track
        Layout.fillWidth: true
        Layout.preferredHeight: 40
        readonly property real knob: 30
        readonly property real frac: row.max > row.min ? (row.value - row.min) / (row.max - row.min) : 0

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: track.knob / 2; width: parent.width - track.knob; height: 8; radius: 4
            color: Theme.d("#3a3f44")
            Rectangle { width: parent.width * track.frac; height: parent.height; radius: 4; color: Theme.d("#2563eb") }
        }
        Rectangle {
            width: track.knob; height: track.knob; radius: width / 2
            anchors.verticalCenter: parent.verticalCenter
            x: track.frac * (parent.width - track.knob)
            color: Theme.d("#ffffff"); border.color: Theme.d("#2563eb"); border.width: 3
        }
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            function pick(mx) {
                const f = Math.max(0, Math.min(1, (mx - track.knob / 2) / (track.width - track.knob)))
                const v = Math.round((row.min + f * (row.max - row.min)) / row.step) * row.step
                if (v !== row.value) {
                    row.moved(v)
                }
            }
            onPressed: (m) => pick(m.x)
            onPositionChanged: (m) => pick(m.x)
        }
    }
}
