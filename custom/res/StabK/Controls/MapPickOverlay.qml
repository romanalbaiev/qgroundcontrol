import QtQuick

// One-shot pick of a point on the map: covers the map (full screen or PiP) and returns the coordinate.
Item {
    id: root
    property real   s: 1
    property var    mapControl
    property string mode: ""          // "" | "takeoff" | "drone" | "mark"
    property rect   mapRect: Qt.rect(0, 0, 0, 0)
    signal picked(string mode, var coordinate)

    visible: mode !== ""
    focus:   visible
    Keys.onEscapePressed: mode = ""

    function refreshRect() {
        if (mapControl) {
            var p = mapControl.mapToItem(root, 0, 0)
            mapRect = Qt.rect(p.x, p.y, mapControl.width, mapControl.height)
        }
    }
    onVisibleChanged: refreshRect()
    Timer { interval: 300; repeat: true; running: root.visible; onTriggered: root.refreshRect() }

    Rectangle {
        x: root.mapRect.x; y: root.mapRect.y
        width: root.mapRect.width; height: root.mapRect.height
        color: "transparent"; border.color: Theme.c("#f4c430"); border.width: 4 * root.s
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.CrossCursor
            onClicked: (mouse) => {
                var p = root.mapControl.mapFromItem(parent, mouse.x, mouse.y)
                var c = root.mapControl.toCoordinate(p, false)
                var m = root.mode
                root.mode = ""
                root.picked(m, c)
            }
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 200 * root.s
        width: hint.implicitWidth + 40 * root.s; height: hint.implicitHeight + 24 * root.s
        radius: 8 * root.s; color: Theme.c("#e6191c1f"); border.color: Theme.c("#f4c430"); border.width: 2 * root.s
        Text {
            id: hint; anchors.centerIn: parent
            color: Theme.c("#ffffff"); font.pixelSize: 22 * root.s; font.bold: true
            text: root.mode === "takeoff" ? qsTr("Торкніться мапи: точка зльоту · Esc — скасувати")
                : root.mode === "mark"    ? qsTr("Торкніться мапи: нова мітка · Esc — скасувати")
                                          : qsTr("Торкніться мапи там, де зараз дрон · Esc — скасувати")
        }
        MouseArea { anchors.fill: parent; onClicked: root.mode = "" }
    }
}
