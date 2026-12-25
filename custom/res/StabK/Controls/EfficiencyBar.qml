import QtQuick

// FR-22.1: flight optimality indicator, vertical bar (board B/D, left edge).
// Bar colours mark the load zones; the marker shows the current load; the label colour is the
// final zone (load and efficiency against the passport).
Item {
    id: root
    property real s: 1
    property var  eff

    readonly property var zoneColors: [Theme.c("#3fc173"), "#f4c430", Theme.c("#e5484d")]

    width:  70 * s
    height: 460 * s

    Text {
        x: 0; y: 0
        text: qsTr("ЕФЕКТ.")
        color: root.eff && root.eff.zone >= 0 ? root.zoneColors[root.eff.zone] : Theme.c("#e8e8e8")
        font.pixelSize: 16 * root.s; font.bold: true
    }
    Item {
        id: bar
        x: 8 * root.s; y: 32 * root.s
        width: 18 * root.s; height: 420 * root.s
        readonly property real g: root.eff ? root.eff.loadGreen / 100 : 0.6
        readonly property real yl: root.eff ? root.eff.loadYellow / 100 : 0.8
        Rectangle { anchors.fill: parent; radius: width / 2; color: Theme.c("#99141619"); border.color: "#555"; border.width: 1 }
        Rectangle { x: 2 * root.s; width: parent.width - 4 * root.s; y: parent.height * (1 - bar.g); height: parent.height * bar.g - 2 * root.s; radius: width / 2; color: Theme.c("#3fc173"); opacity: 0.85 }
        Rectangle { x: 2 * root.s; width: parent.width - 4 * root.s; y: parent.height * (1 - bar.yl); height: parent.height * (bar.yl - bar.g); color: "#f4c430"; opacity: 0.85 }
        Rectangle { x: 2 * root.s; width: parent.width - 4 * root.s; y: 2 * root.s; height: parent.height * (1 - bar.yl) - 2 * root.s; radius: width / 2; color: Theme.c("#e5484d"); opacity: 0.85 }
        Text {   // marker ◀ at the current load
            visible: root.eff && root.eff.available
            x: parent.width + 2 * root.s
            y: parent.height * (1 - (root.eff ? root.eff.load / 100 : 0)) - height / 2
            text: "◀"; color: Theme.c("#ffffff"); font.pixelSize: 26 * root.s
        }
    }
    Text {
        anchors.top: bar.bottom; anchors.topMargin: 6 * root.s
        width: 160 * root.s
        wrapMode: Text.WordWrap
        visible: root.eff && root.eff.reason !== ""
        text: root.eff ? root.eff.reason : ""
        color: Theme.c("#e8e8e8"); font.pixelSize: 14 * root.s
    }
}
