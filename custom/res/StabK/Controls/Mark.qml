import QtQuick

// ✕ and ✓ drawn from two bars: the Windows UI font has no Dingbats glyphs (they showed as boxes)
Item {
    id: root
    property string kind: "cross"      // "cross" or "check"
    property real   size: 18
    property real   thickness: Math.max(2, size / 7)
    property color  color: Theme.d("#ffffff")
    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    // cross: two diagonals through the middle
    Rectangle {
        visible: root.kind === "cross"
        anchors.centerIn: parent
        width: root.size * 1.25; height: root.thickness; radius: height / 2
        color: root.color; rotation: 45; antialiasing: true
    }
    Rectangle {
        visible: root.kind === "cross"
        anchors.centerIn: parent
        width: root.size * 1.25; height: root.thickness; radius: height / 2
        color: root.color; rotation: -45; antialiasing: true
    }
    // check: short stroke down-right, long stroke up-right, meeting low left of centre
    Rectangle {
        visible: root.kind === "check"
        x: root.size * 0.06; y: root.size * 0.58
        width: root.size * 0.42; height: root.thickness; radius: height / 2
        color: root.color; rotation: 45; transformOrigin: Item.Left; antialiasing: true
    }
    Rectangle {
        visible: root.kind === "check"
        x: root.size * 0.33; y: root.size * 0.86
        width: root.size * 0.85; height: root.thickness; radius: height / 2
        color: root.color; rotation: -52; transformOrigin: Item.Left; antialiasing: true
    }
}
