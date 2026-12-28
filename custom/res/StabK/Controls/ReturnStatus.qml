import QtQuick

// Home / no-radio state from stabret.lua (queue item 20). Small chips under the top bar on the left:
// what the drone will do if the radio goes, visible before the loss and kept as last known after it.
// Hidden when the script never reported (RET_ST did not come on this connection).
Column {
    id: root
    property real s: 1
    property var  ret          // StabReturn
    property bool stale: false // telemetry lost: last state shown grey

    spacing: 6 * s
    visible: ret && ret.seen

    readonly property color _green:  Theme.c("#3fc173")
    readonly property color _yellow: "#f4c430"

    function _dot(level) { return level === 2 ? _green : level === 1 ? _yellow : (level === 0 ? Theme.c("#b8bcc2") : "transparent") }

    OsdChip {
        s: root.s * 0.8
        text:      root.ret ? root.ret.homeText : ""
        dot:       root.stale || !root.ret ? Theme.c("#6b7075") : root._dot(root.ret.homeLevel)
        textColor: root.stale || (root.ret && root.ret.homeLevel < 0) ? Theme.c("#8a8f94") : Theme.c("#f4f4f4")
        color:     Theme.b("#cc191c1f")
    }
    OsdChip {
        s: root.s * 0.8
        text:      root.ret ? root.ret.sfText : ""
        dot:       root.stale || !root.ret ? Theme.c("#6b7075") : (root.ret.sfLevel === 1 ? root._yellow : "transparent")
        textColor: root.stale || (root.ret && root.ret.sfLevel < 0) ? Theme.c("#8a8f94")
                 : (root.ret && root.ret.sfLevel === 1 ? root._yellow : Theme.c("#f4f4f4"))
        color:     Theme.b("#cc191c1f")
    }
    Text {
        visible: root.stale && root.ret && root.ret.ageSec >= 0
        text: qsTr("останнє відоме, %1 с тому").arg(root.ret ? root.ret.ageSec : 0)
        color: Theme.c("#8a8f94"); font.pixelSize: 14 * root.s
    }
}
