import QtQuick

// Drag grip drawn as 2×3 dots, so it shows on every platform (no font glyph needed)
Grid {
    property real dot: 5
    property color dotColor: Theme.c("#d0d4d8")
    columns: 2
    spacing: dot
    Repeater {
        model: 6
        Rectangle { width: dot; height: dot; radius: dot / 2; color: dotColor }
    }
}
