import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings row: label, value, − / + buttons (large targets for gloves). isSwitch = on/off toggle.
// Tapping the value opens a box to type an exact number.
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
    Rectangle {
        Layout.preferredWidth: 110
        Layout.preferredHeight: 40
        radius: 6
        color: valueMa.pressed ? Theme.d("#3a3f44") : "transparent"
        border.color: row.isSwitch ? "transparent" : Theme.d("#5b5f63")
        Text {
            anchors.fill: parent
            anchors.rightMargin: 8
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            color: row.pending ? "#f4c430" : Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true
            text: row.isSwitch ? (row.value >= 0.5 ? qsTr("увімк.") : qsTr("вимк."))
                               : (isNaN(row.value) ? "—" : row.value.toFixed(row.decimals) + (row.units ? " " + row.units : ""))
        }
        MouseArea {
            id: valueMa
            anchors.fill: parent
            enabled: !row.isSwitch
            onClicked: entry.open()
        }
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

    Popup {
        id: entry
        parent: Overlay.overlay
        modal: true
        focus: true
        width: Math.min(440, parent ? parent.width - 40 : 440)
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? parent.height * 0.08 : 0      // upper part: the on-screen keyboard covers the bottom
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        property string error

        function accept() {
            var t = field.text.trim().replace(",", ".")
            var v = Number(t)
            if (t === "" || isNaN(v)) {
                error = qsTr("Введіть число")
                return
            }
            if (v < row.min || v > row.max) {
                error = qsTr("Допустимо від %1 до %2").arg(row.min).arg(row.max)
                return
            }
            var k = Math.pow(10, row.decimals)
            row.changed(Math.round(v * k) / k)
            close()
        }

        onOpened: {
            error = ""
            field.text = isNaN(row.value) ? "" : row.value.toFixed(row.decimals)
            field.forceActiveFocus()
            field.selectAll()
        }

        background: Rectangle { color: Theme.d("#1c1f22"); border.color: Theme.d("#5b5f63"); radius: 8 }

        contentItem: ColumnLayout {
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: row.label
                color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TextField {
                    id: field
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    font.pixelSize: 20
                    color: "#ffffff"
                    selectByMouse: true
                    inputMethodHints: row.decimals > 0 ? Qt.ImhFormattedNumbersOnly : Qt.ImhDigitsOnly
                    background: Rectangle { color: Theme.d("#24282c"); border.color: field.activeFocus ? Theme.d("#4fc3f7") : Theme.d("#5b5f63"); radius: 6 }
                    onAccepted: entry.accept()
                    onTextChanged: entry.error = ""
                }
                Text { visible: row.units !== ""; text: row.units; color: Theme.d("#e8e8e8"); font.pixelSize: 16 }
            }
            Text {
                Layout.fillWidth: true
                text: entry.error !== "" ? entry.error : (row.max - row.min < 1e8 ? qsTr("Від %1 до %2").arg(row.min).arg(row.max) : qsTr("Введіть число"))
                color: entry.error !== "" ? "#ff6b6b" : Theme.d("#a8acb0"); font.pixelSize: 13
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Repeater {
                    model: [qsTr("Скасувати"), qsTr("Готово")]
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 44
                        radius: 6
                        color: btnMa.pressed ? Theme.d("#3a3f44") : (index === 1 ? Theme.d("#2e5e3e") : Theme.d("#24282c"))
                        border.color: Theme.d("#5b5f63")
                        Text { anchors.centerIn: parent; text: modelData; color: Theme.d("#ffffff"); font.pixelSize: 16 }
                        MouseArea { id: btnMa; anchors.fill: parent; onClicked: index === 1 ? entry.accept() : entry.close() }
                    }
                }
            }
        }
    }
}
