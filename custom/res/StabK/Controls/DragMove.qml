import QtQuick

// Drag to move the target panel. The position is kept in GcsOptions as a fraction of the free area
// (key), and target.place() re-binds it so it follows window size changes.
MouseArea {
    id: area

    property Item   target: parent
    property var    ui
    property string key
    property real   reserveBottom: 0    // room kept under the target (e.g. its grip)

    readonly property real _w: target.width * target.scale     // panels scale from their top-left corner
    readonly property real _h: target.height * target.scale
    property bool _moved: false

    anchors.fill:   parent
    drag.target:    target
    drag.axis:      Drag.XAndYAxis
    drag.minimumX:  0
    drag.minimumY:  0
    drag.maximumX:  target.parent ? target.parent.width - _w : 0
    drag.maximumY:  target.parent ? target.parent.height - _h - reserveBottom : 0
    drag.threshold: 8
    cursorShape:    drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor

    onPressed:          _moved = false
    onPositionChanged:  if (drag.active) _moved = true
    onReleased: {
        if (!_moved || !ui || !target.parent) {
            return
        }
        const fw = target.parent.width - _w
        const fh = target.parent.height - _h - reserveBottom
        ui.setPos(key, fw > 0 ? target.x / fw : 0, fh > 0 ? target.y / fh : 0)
        target.place()
    }
}
