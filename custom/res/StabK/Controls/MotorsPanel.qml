import QtQuick

// Board B/D bottom right: motor outputs / RPM («ОБЕРТИ»). The attitude indicator is a separate item.
Rectangle {
    id: root
    property real s: 1
    property var  eff

    // compact and semi-transparent so the video stays visible behind it
    width:  168 * s
    height: 184 * s
    radius: 8 * s
    color:  Theme.c("#660d0f11")

    Text {
        x: 12 * root.s; y: 12 * root.s
        color: Theme.c("#e8eaec"); font.pixelSize: 14 * root.s; style: Text.Outline; styleColor: Theme.c("#000000")
        text: root.eff && root.eff.motorRpm.length > 0 ? qsTr("ОБЕРТИ · об/хв") : qsTr("ОБЕРТИ · вихід, %")
    }
    Row {
        visible: root.eff && root.eff.available
        x: 20 * root.s; y: 38 * root.s
        spacing: 22 * root.s
        Repeater {
            model: root.eff ? root.eff.motorOutputs : []
            Item {
                width: 13 * root.s; height: 140 * root.s   // 50 % narrower than board B/D
                readonly property real pct: isNaN(modelData) ? 0 : modelData
                readonly property color col: !root.eff ? Theme.c("#8b9096")
                                             : pct > root.eff.loadYellow ? Theme.c("#e5484d")
                                             : pct > root.eff.loadGreen ? "#f4c430" : Theme.c("#3fc173")
                Rectangle { width: parent.width; height: 100 * root.s; radius: 2 * root.s; color: Theme.c("#803a3d40") }
                Rectangle {
                    width: parent.width; radius: 2 * root.s; color: parent.col
                    height: 100 * root.s * parent.pct / 100
                    y: 100 * root.s - height
                }
                Text {
                    y: 104 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: Theme.c("#ffffff"); font.pixelSize: 14 * root.s; style: Text.Outline; styleColor: Theme.c("#000000")
                    text: root.eff && root.eff.motorRpm.length > index
                          ? (root.eff.motorRpm[index] / 1000).toFixed(1) + "k" : Math.round(parent.pct) + "%"
                }
                Text {
                    y: 122 * root.s; anchors.horizontalCenter: parent.horizontalCenter
                    color: Theme.c("#e8eaec"); font.pixelSize: 12 * root.s; style: Text.Outline; styleColor: Theme.c("#000000"); text: "M" + (index + 1)
                }
            }
        }
    }
    Text {
        visible: !root.eff || !root.eff.available
        x: 12 * root.s; y: 80 * root.s; width: 148 * root.s; wrapMode: Text.WordWrap
        color: Theme.c("#e8eaec"); font.pixelSize: 13 * root.s; style: Text.Outline; styleColor: Theme.c("#000000")
        text: qsTr("Немає даних моторів (SERVO_OUTPUT_RAW)")
    }
}
