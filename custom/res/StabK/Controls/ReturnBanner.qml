import QtQuick

// The return in progress (RET_ST hundreds) and "Пульт є: клацни режим", which stays until the
// phase is back to 0. Shown in the centre column with the other warnings.
Column {
    id: root
    property real s: 1
    property var  ret
    property bool stale: false

    spacing: 8 * s
    visible: ret && (ret.phaseText !== "" || ret.stickyText !== "")

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: root.ret && root.ret.phaseText !== ""
        width:   phaseLbl.implicitWidth + 48 * root.s
        height:  phaseLbl.implicitHeight + 24 * root.s
        radius:  8 * root.s
        // by compass: red; going home / hovering: amber; grey when it is only the last known state
        color: root.stale ? Theme.c("#4a4e52") : (root.ret && root.ret.phase === 2 ? Theme.c("#b4232a") : Theme.c("#8a6a10"))
        Text {
            id: phaseLbl
            anchors.centerIn: parent
            color: Theme.c("#ffffff"); font.pixelSize: 26 * root.s; font.bold: true
            text: root.ret ? root.ret.phaseText + (root.stale ? qsTr(" (останнє відоме)") : "") : ""
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: root.ret && root.ret.stickyText !== ""
        width:   stickyLbl.implicitWidth + 40 * root.s
        height:  stickyLbl.implicitHeight + 20 * root.s
        radius:  8 * root.s
        color:   Theme.c("#8a6a10")
        Text {
            id: stickyLbl
            anchors.centerIn: parent
            color: Theme.c("#ffffff"); font.pixelSize: 22 * root.s; font.bold: true
            text: root.ret ? root.ret.stickyText : ""
        }
    }
}
