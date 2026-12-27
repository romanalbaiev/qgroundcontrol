import QtQuick
import QtQuick.Layouts

// Compass quality scale for the pilot (Roman 27.12): one verdict and a green / yellow / red bar for
// each thing it rests on, with a marker where the drone is now. The zones match FlightHealth:
//   offsets |COMPASS_OFS|: up to 600 good, up to COMPASS_OFFS_MAX weak, above it the FC will not arm; 0 = never calibrated
//   EKF compass variance (heading from the compass): below 0.5 good, 0.5-0.8 interference, 0.8+ rejected
//   fit of the last calibration made in the app: up to 8 good, up to 16 accepted (COMPASS_CAL_FIT), above fails
ColumnLayout {
    id: root
    property var health
    property var cal
    spacing: 6

    readonly property int _state: health ? health.compassState : -1
    readonly property color _green: Theme.d("#5DCAA5")
    readonly property color _amber: Theme.d("#EF9F27")
    readonly property color _red:   Theme.d("#E24B4A")

    // value → 0..1 along the bar: the green zone takes the first half, yellow to 0.85, red the rest
    function _pos(v, okMax, weakMax, redMax) {
        if (isNaN(v)) return -1
        if (v <= okMax) return 0.5 * v / okMax
        if (v <= weakMax) return 0.5 + 0.35 * (v - okMax) / (weakMax - okMax)
        return Math.min(1, 0.85 + 0.15 * (v - weakMax) / Math.max(1e-6, redMax - weakMax))
    }

    Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: verdict.implicitHeight + 18; radius: 8
        color: root._state === 1 ? Theme.d("#1d3b33") : root._state === 2 ? Theme.d("#3d3218") : root._state === 0 ? Theme.d("#3d1c1c") : Theme.d("#1b1e21")
        border.color: root._state === 1 ? root._green : root._state === 2 ? root._amber : root._state === 0 ? root._red : Theme.d("#3a3f44")
        Text {
            id: verdict
            x: 12; width: parent.width - 24; anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.WordWrap
            color: Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true
            text: root._state === 1 ? qsTr("Компас: ДОБРЕ — можна летіти з курсом від компаса")
                : root._state === 2 ? qsTr("Компас: ПРИЙНЯТНО — летіти можна, краще перекалібрувати подалі від металу")
                : root._state === 0 ? qsTr("Компас: ПОГАНО — не злітати з курсом від компаса, спершу калібрувати")
                : qsTr("Компас: даних ще немає")
        }
    }

    component Scale: ColumnLayout {
        id: sc
        property string title
        property string valueText
        property real   pos: -1           // 0..1, -1 = unknown
        property string okText
        property string weakText
        property string badText
        Layout.fillWidth: true
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            Text { text: sc.title; color: Theme.d("#e8e8e8"); font.pixelSize: 14; font.bold: true }
            Item { Layout.fillWidth: true }
            Text { text: sc.valueText; color: Theme.d("#ffffff"); font.pixelSize: 14 }
        }
        Item {
            Layout.fillWidth: true; Layout.preferredHeight: 16
            Row {
                anchors.fill: parent
                Rectangle { width: parent.width * 0.5;  height: 10; y: 3; color: root._green; opacity: 0.75 }
                Rectangle { width: parent.width * 0.35; height: 10; y: 3; color: root._amber; opacity: 0.75 }
                Rectangle { width: parent.width * 0.15; height: 10; y: 3; color: root._red; opacity: 0.75 }
            }
            Rectangle {     // where the drone is now
                visible: sc.pos >= 0
                x: Math.max(0, Math.min(parent.width - width, parent.width * sc.pos - width / 2))
                width: 6; height: 16; radius: 2
                color: Theme.d("#ffffff"); border.color: Theme.d("#000000")
            }
        }
        Item {
            Layout.fillWidth: true; Layout.preferredHeight: 15
            Text { x: 0;                    width: parent.width * 0.5 - 4;  text: sc.okText;   color: Theme.d("#b8bcc2"); font.pixelSize: 11; elide: Text.ElideRight }
            Text { x: parent.width * 0.5;   width: parent.width * 0.35 - 4; text: sc.weakText; color: Theme.d("#b8bcc2"); font.pixelSize: 11; elide: Text.ElideRight }
            Text { x: parent.width * 0.85;  width: parent.width * 0.15;     text: sc.badText;  color: Theme.d("#b8bcc2"); font.pixelSize: 11; elide: Text.ElideRight }
        }
    }

    Scale {
        readonly property real len: root.health ? root.health.compassOffsets : NaN
        readonly property real lim: root.health && root.health.compassOffsMax > 0 ? root.health.compassOffsMax : 1800
        title: qsTr("Зміщення після калібрування")
        valueText: isNaN(len) ? qsTr("ще не отримано") : len === 0 ? qsTr("0 — НЕ КАЛІБРОВАНО") : Math.round(len)
        pos: isNaN(len) ? -1 : len === 0 ? 1 : root._pos(len, 600, lim, lim * 1.3)
        okText: qsTr("до 600 — норма"); weakText: qsTr("до %1 — метал/магніт поруч").arg(Math.round(lim)); badText: qsTr("арм не пройде")
    }
    Scale {
        readonly property real v: root.health ? root.health.compassVariance : NaN
        title: qsTr("Довіра EKF до компаса зараз")
        valueText: isNaN(v) ? qsTr("курс не від компаса або ще немає") : v.toFixed(2)
        pos: root._pos(v, 0.5, 0.8, 1.2)
        okText: qsTr("до 0,5 — норма"); weakText: qsTr("до 0,8 — завади"); badText: qsTr("не довіряє")
    }
    Scale {
        readonly property real f: root.cal ? root.cal.lastFitness : NaN
        title: qsTr("Якість останнього калібрування")
        valueText: isNaN(f) ? qsTr("в застосунку ще не калібрували") : qsTr("%1 · %2").arg(f.toFixed(1)).arg(root.cal.lastDate)
        pos: root._pos(f, 8, 16, 24)
        okText: qsTr("до 8 — добре"); weakText: qsTr("до 16 — слабке"); badText: qsTr("не пройде")
    }
}
