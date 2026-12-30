import QtQuick

// «ДІМ», route waypoints and the pilot's own marks drawn over the video. Points outside the frame are shown as arrows at the edge.
Item {
    id: root
    property real s: 1
    property var  nav
    property real topLimit: 0       // px: edge arrows stay between the OSD strips
    property real bottomLimit: height

    function fmtDist(m) { return m >= 1000 ? (m / 1000).toFixed(1) + " км" : Math.round(m) + " м" }

    Repeater {
        model: root.nav ? root.nav.points : []
        Item {
            readonly property bool home: modelData.kind === "home"
            readonly property bool mark: modelData.kind === "mark"
            readonly property color col: home ? "#f4c430" : (mark ? "#ff5ce1" : (modelData.current ? "#ff8a3d" : "#4cc3ff"))
            x: (modelData.inFrame ? modelData.x : modelData.edgeX) * root.width
            y: modelData.inFrame ? modelData.y * root.height
                                 : Math.max(root.topLimit + 20 * root.s, Math.min(root.bottomLimit - 30 * root.s, modelData.edgeY * root.height))

            // in frame: home = diamond, waypoint = numbered circle, mark = square with a dot
            Rectangle {
                visible: modelData.inFrame
                width: (parent.home || parent.mark ? 26 : 34) * root.s; height: width
                x: -width / 2; y: -height / 2
                radius: parent.home || parent.mark ? 0 : width / 2
                rotation: parent.home ? 45 : 0
                color: "transparent"; border.color: parent.col; border.width: 3 * root.s
                Rectangle {
                    visible: parent.parent.mark
                    anchors.centerIn: parent
                    width: 6 * root.s; height: width; radius: width / 2
                    color: parent.parent.col
                }
                Text {
                    visible: !parent.parent.home && !parent.parent.mark
                    anchors.centerIn: parent
                    text: modelData.label; color: parent.parent.col
                    font.pixelSize: 17 * root.s; font.bold: true
                }
            }
            // outside: arrow pointing to the point (a glyph: the list is rebuilt 10×/s, Canvas would flicker)
            Text {
                visible: !modelData.inFrame
                anchors.centerIn: parent
                rotation: modelData.arrow
                text: "▶"   // geometric shapes block: present in the Windows UI font, unlike ➤
                color: parent.col
                font.pixelSize: 34 * root.s
            }
            Rectangle {
                x: 22 * root.s; y: -14 * root.s
                width: lbl.implicitWidth + 12 * root.s; height: lbl.implicitHeight + 4 * root.s
                radius: 4 * root.s; color: Theme.c("#cc0d0f11")
                Text {
                    id: lbl; anchors.centerIn: parent
                    color: parent.parent.col; font.pixelSize: 17 * root.s; font.bold: true
                    text: (parent.parent.home || parent.parent.mark ? modelData.label : qsTr("Т%1").arg(modelData.label)) + " · " + root.fmtDist(modelData.dist)
                }
            }
        }
    }
}
