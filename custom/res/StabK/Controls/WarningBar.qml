import QtQuick

// Fixed warnings from FlightHealth (limits come from FC parameters). Critical ones blink red.
Column {
    id: root
    property real s: 1
    property var  health

    spacing: 8 * s

    Repeater {
        model: root.health ? root.health.warnings : []
        Rectangle {
            readonly property bool critical: modelData.level >= 2
            anchors.horizontalCenter: parent.horizontalCenter
            width:  lbl.implicitWidth + 48 * root.s
            height: lbl.implicitHeight + 20 * root.s
            radius: 8 * root.s
            color:  critical ? "#b4232a" : "#8a6a10"
            SequentialAnimation on opacity {
                running: critical
                loops: Animation.Infinite
                NumberAnimation { to: 0.55; duration: 450 }
                NumberAnimation { to: 1.0; duration: 450 }
            }
            Text {
                id: lbl
                anchors.centerIn: parent
                color: "#ffffff"; font.pixelSize: 24 * root.s; font.bold: true
                text: modelData.text
            }
        }
    }
}
