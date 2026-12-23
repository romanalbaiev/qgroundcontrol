import QtQuick

// Board B/D bottom right: compact attitude (FR-11) + motor outputs / RPM («ОБЕРТИ»)
Rectangle {
    id: root
    property real s: 1
    property var  vehicle
    property var  eff

    width:  430 * s
    height: 230 * s
    radius: 8 * s
    color:  "#d90d0f11"

    readonly property real _roll:  vehicle ? vehicle.roll.rawValue : 0
    readonly property real _pitch: vehicle ? vehicle.pitch.rawValue : 0

    Item {   // attitude
        x: 16 * root.s; y: 16 * root.s
        width: 196 * root.s; height: width
        clip: true
        Rectangle { anchors.fill: parent; radius: width / 2; color: "#4a8bd0" }
        Item {
            anchors.fill: parent
            rotation: -root._roll
            Rectangle {
                width: parent.width * 2; height: parent.height * 2
                x: -parent.width / 2
                y: parent.height / 2 + root._pitch * parent.height / 90
                color: "#7a5a37"
            }
        }
        Rectangle { x: parent.width / 2 - 50 * root.s; y: parent.height / 2 - 2 * root.s; width: 100 * root.s; height: 4 * root.s; color: "#f4c430" }
        Rectangle { anchors.fill: parent; radius: width / 2; color: "transparent"; border.color: "#0d0f11"; border.width: 6 * root.s }
    }

    Text {
        x: 236 * root.s; y: 18 * root.s
        color: "#c9ced3"; font.pixelSize: 15 * root.s
        text: root.eff && root.eff.motorRpm.length > 0 ? qsTr("ОБЕРТИ · об/хв") : qsTr("ОБЕРТИ · вихід, %")
    }
    Row {
        visible: root.eff && root.eff.available
        x: 246 * root.s; y: 46 * root.s
        spacing: 35 * root.s
        Repeater {
            model: root.eff ? root.eff.motorOutputs : []
            Item {
                width: 13 * root.s; height: 150 * root.s   // 50 % narrower than board B/D
                readonly property real pct: isNaN(modelData) ? 0 : modelData
                readonly property color col: !root.eff ? "#8b9096"
                                             : pct > root.eff.loadYellow ? "#e5484d"
                                             : pct > root.eff.loadGreen ? "#f4c430" : "#3fc173"
                Rectangle { width: parent.width; height: 110 * root.s; radius: 2 * root.s; color: "#3a3d40" }
                Rectangle {
                    width: parent.width; radius: 2 * root.s; color: parent.col
                    height: 110 * root.s * parent.pct / 100
                    y: 110 * root.s - height
                }
                Text {
                    y: 116 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: "#ffffff"; font.pixelSize: 15 * root.s
                    text: root.eff && root.eff.motorRpm.length > index
                          ? (root.eff.motorRpm[index] / 1000).toFixed(1) + "k" : Math.round(parent.pct) + "%"
                }
                Text {
                    y: 136 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: "#c9ced3"; font.pixelSize: 13 * root.s; text: "M" + (index + 1)
                }
            }
        }
    }
    Text {
        visible: !root.eff || !root.eff.available
        x: 240 * root.s; y: 100 * root.s; width: 200 * root.s; wrapMode: Text.WordWrap
        color: "#c9ced3"; font.pixelSize: 14 * root.s
        text: qsTr("Немає даних моторів (SERVO_OUTPUT_RAW)")
    }
}
