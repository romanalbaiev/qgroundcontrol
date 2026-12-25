import QtQuick
import QtQuick.Layouts

// Settings row: label, value, − / + buttons (large targets for gloves). isSwitch = on/off toggle.
RowLayout {
    id: row
    property string label
    property real   value: 0
    property real   step: 1
    property real   min: -1e9
    property real   max: 1e9
    property int    decimals: 0
    property string units
    property bool   isSwitch: false
    property bool   pending: false
    signal changed(real v)

    spacing: 10
    Layout.fillWidth: true

    Text { Layout.fillWidth: true; text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
    Text {
        Layout.preferredWidth: 110
        horizontalAlignment: Text.AlignRight
        color: row.pending ? "#f4c430" : Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true
        text: row.isSwitch ? (row.value >= 0.5 ? qsTr("увімк.") : qsTr("вимк."))
                           : (isNaN(row.value) ? "—" : row.value.toFixed(row.decimals) + (row.units ? " " + row.units : ""))
    }
    Repeater {
        model: row.isSwitch ? [qsTr("змінити")] : ["−", "+"]
        Rectangle {
            Layout.preferredWidth: row.isSwitch ? 96 : 46
            Layout.preferredHeight: 40
            radius: 6
            color: ma.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c")
            border.color: Theme.d("#5b5f63")
            Text { anchors.centerIn: parent; text: modelData; color: Theme.d("#ffffff"); font.pixelSize: row.isSwitch ? 14 : 22 }
            MouseArea {
                id: ma
                anchors.fill: parent
                onClicked: {
                    var v = row.isSwitch ? (row.value >= 0.5 ? 0 : 1)
                                         : row.value + (index === 0 ? -row.step : row.step)
                    v = Math.max(row.min, Math.min(row.max, Math.round(v / row.step) * row.step))
                    row.changed(v)
                }
            }
        }
    }
}
