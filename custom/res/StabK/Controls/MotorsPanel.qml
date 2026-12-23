import QtQuick

// Board B/D bottom right: compact attitude (FR-11) + motor outputs / RPM («ОБЕРТИ»)
Rectangle {
    id: root
    property real s: 1
    property var  vehicle
    property var  eff

    // compact and semi-transparent so the video stays visible behind it
    width:  344 * s
    height: 184 * s
    radius: 8 * s
    color:  "#660d0f11"

    readonly property real _roll:  vehicle ? vehicle.roll.rawValue : 0
    readonly property real _pitch: vehicle ? vehicle.pitch.rawValue : 0

    AttitudePfd {   // FR-11
        x: 12 * root.s; y: 12 * root.s
        width: 160 * root.s; height: width
        s: root.s
        roll: root._roll
        pitch: root._pitch
    }

    // Drag anywhere on the panel to move it; the layer stores the position
    signal moved()
    MouseArea {
        anchors.fill: parent
        drag.target: root
        drag.axis: Drag.XAndYAxis
        drag.minimumX: 0; drag.minimumY: 0
        drag.maximumX: root.parent ? root.parent.width - root.width : 0
        drag.maximumY: root.parent ? root.parent.height - root.height : 0
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onReleased: root.moved()
    }

    Text {
        x: 188 * root.s; y: 12 * root.s
        color: "#e8eaec"; font.pixelSize: 14 * root.s; style: Text.Outline; styleColor: "#000000"
        text: root.eff && root.eff.motorRpm.length > 0 ? qsTr("ОБЕРТИ · об/хв") : qsTr("ОБЕРТИ · вихід, %")
    }
    Row {
        visible: root.eff && root.eff.available
        x: 196 * root.s; y: 38 * root.s
        spacing: 22 * root.s
        Repeater {
            model: root.eff ? root.eff.motorOutputs : []
            Item {
                width: 13 * root.s; height: 140 * root.s   // 50 % narrower than board B/D
                readonly property real pct: isNaN(modelData) ? 0 : modelData
                readonly property color col: !root.eff ? "#8b9096"
                                             : pct > root.eff.loadYellow ? "#e5484d"
                                             : pct > root.eff.loadGreen ? "#f4c430" : "#3fc173"
                Rectangle { width: parent.width; height: 100 * root.s; radius: 2 * root.s; color: "#803a3d40" }
                Rectangle {
                    width: parent.width; radius: 2 * root.s; color: parent.col
                    height: 100 * root.s * parent.pct / 100
                    y: 100 * root.s - height
                }
                Text {
                    y: 104 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: "#ffffff"; font.pixelSize: 14 * root.s; style: Text.Outline; styleColor: "#000000"
                    text: root.eff && root.eff.motorRpm.length > index
                          ? (root.eff.motorRpm[index] / 1000).toFixed(1) + "k" : Math.round(parent.pct) + "%"
                }
                Text {
                    y: 122 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: "#e8eaec"; font.pixelSize: 12 * root.s; style: Text.Outline; styleColor: "#000000"; text: "M" + (index + 1)
                }
            }
        }
    }
    Text {
        visible: !root.eff || !root.eff.available
        x: 188 * root.s; y: 80 * root.s; width: 148 * root.s; wrapMode: Text.WordWrap
        color: "#e8eaec"; font.pixelSize: 13 * root.s; style: Text.Outline; styleColor: "#000000"
        text: qsTr("Немає даних моторів (SERVO_OUTPUT_RAW)")
    }
}
