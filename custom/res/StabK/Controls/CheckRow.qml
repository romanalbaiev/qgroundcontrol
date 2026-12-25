import QtQuick
import QtQuick.Layouts

// Settings row: a large check box and its label; the whole row is the tap target (gloves).
Rectangle {
    id: row
    property string label
    property bool   checked: false
    signal toggled(bool checked)

    Layout.fillWidth: true
    Layout.preferredHeight: 44
    radius: 6
    color: ma.pressed ? Theme.d("#3a3f44") : "transparent"

    Rectangle {
        id: box
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: 32; height: 32; radius: 6
        color: row.checked ? Theme.d("#2563eb") : Theme.d("#24282c")
        border.width: 2
        border.color: row.checked ? Theme.d("#2563eb") : Theme.d("#8a8f94")
        Mark { anchors.centerIn: parent; visible: row.checked; kind: "check"; size: 20; color: Theme.d("#ffffff") }
    }
    Text {
        anchors.left: box.right; anchors.leftMargin: 14
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: row.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap
    }
    MouseArea { id: ma; anchors.fill: parent; onClicked: row.toggled(!row.checked) }
}
