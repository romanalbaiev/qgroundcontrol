import QtQuick
import QtQuick.Layouts

import QGroundControl

// Diagnostics on demand (FR-02, FR-04, FR-19, link and Stab-K details). Read-only.
Rectangle {
    id: root
    property var vehicle
    property var power
    property var health
    property var stabK
    property var ui
    readonly property var _ret: QGroundControl.corePlugin.stabReturn
    signal closed()

    color: Theme.d("#99000000")

    function num(v, d, unit) { return (v === undefined || isNaN(v)) ? "—" : v.toFixed(d) + (unit ? " " + unit : "") }

    readonly property var _rows: [
        { section: qsTr("Живлення") },
        { label: qsTr("Напруга"),            value: num(power ? power.voltage : NaN, 2, qsTr("В")) },
        { label: qsTr("Банок · на банку"),   value: (power && power.cells > 0 ? power.cells + "S · " : "") + num(power ? power.cellVoltage : NaN, 2, qsTr("В")) },
        { label: qsTr("Струм"),              value: num(power ? power.current : NaN, 1, qsTr("А")) },
        { label: qsTr("Спожито від увімкнення"), value: num(power ? power.consumedMah : NaN, 0, qsTr("мА·год")) },
        { label: qsTr("Заряд (оцінка)"),     value: power && !isNaN(power.percent)
                                                    ? Math.round(power.percent) + "% · " + (power.percentFromVoltage ? qsTr("за напругою") : qsTr("за спожитим"))
                                                    : "—" },
        { label: qsTr("Залишок часу"),       value: num(power ? power.minutesLeft : NaN, 0, qsTr("хв")) },
        { section: qsTr("Зв'язок") },
        { label: qsTr("Сигнал ELRS"),        value: power && power.rssiPct >= 0 ? power.rssiPct + "%" : "—" },
        { label: qsTr("Телеметрія"),         value: health ? num(health.msgRate, 1, qsTr("повідомл./с")) : "—" },
        { label: qsTr("Вік даних"),          value: health ? num(health.dataAge, 1, qsTr("с")) : "—" },
        { label: qsTr("Потоки"),             value: ui ? ui.streamStatus : "—" },
        { label: qsTr("З'єднання"),          value: vehicle ? vehicle.vehicleLinkManager.primaryLinkName : "—" },
        { section: qsTr("Навігація") },
        { label: qsTr("Курс"),               value: health ? health.headingSource : "—" },
        { label: qsTr("Компас: стан"),       value: health ? health.compassText : "—" },
        { label: qsTr("Повернення"),         value: !_ret ? "—"
                                                   : (_ret.seen ? qsTr("%1 · %2 · RET_ST %3 с тому").arg(_ret.homeText).arg(_ret.sfText).arg(_ret.ageSec)
                                                                : (_ret.scriptMissing ? qsTr("скрипта повернення немає") : qsTr("RET_ST ще не було"))) },
        { label: qsTr("EKF: орієнтація"),    value: !health || !health.ekfKnown ? "—" : (health.ekfAttitude ? qsTr("так") : qsTr("НІ")) },
        { label: qsTr("EKF: позиція"),       value: !health || !health.ekfKnown ? "—" : (health.ekfHorizPos ? qsTr("так") : qsTr("немає")) },
        { label: qsTr("Failsafe"),           value: health ? (health.failsafe ? qsTr("АКТИВНИЙ") : qsTr("ні")) : "—" },
        { section: qsTr("Stab-K") },
        { label: qsTr("Стан"),               value: stabK ? stabK.stateText : "—" },
        { label: qsTr("Зв'язок зі Stab-K"),  value: stabK && stabK.connected ? (stabK.viaRelay ? qsTr("через політник (stabk_relay.lua)") : qsTr("напряму")) : "—" },
        { label: qsTr("Якість · кадри/с"),   value: stabK && stabK.connected ? stabK.quality + "% · " + stabK.fps : "—" },
        { label: qsTr("Температура Pi"),     value: stabK && stabK.connected ? stabK.cpuTemp + " °C" : "—" },
        { label: qsTr("Похибка позиції"),    value: stabK ? num(stabK.hAcc, 1, qsTr("м")) : "—" },
        { label: qsTr("Місце для запису"),   value: !stabK || isNaN(stabK.diskMinutes) ? qsTr("невідомо")
                                                    : Math.round(stabK.diskMinutes) + qsTr(" хв") + (stabK.diskMinutes < 30 ? qsTr(" — МАЛО") : (stabK.diskMinutes < 60 ? qsTr(" — закінчується") : "")) },
        { section: qsTr("Відео") },
        { label: qsTr("Потік"),              value: QGroundControl.videoManager.hasVideo ? qsTr("є") : qsTr("немає") },
        { label: _usb && _usb.source === 1 ? qsTr("Окуляри USB") : qsTr("USB-карта"), value: !_usb || !_usb.supported ? qsTr("лише на Android")
                                                    : _usb.status + (_usb.format ? " · " + _usb.format : "") + (_usb.active ? " · " + _usb.fps.toFixed(0) + qsTr(" к/с") : "") }
    ]
    readonly property var _usb: QGroundControl.corePlugin.usbVideo

    MouseArea { anchors.fill: parent; onClicked: root.closed() }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 620)
        height: Math.min(parent.height - 40, 800)
        radius: 10
        color: Theme.d("#16191c")
        border.color: Theme.d("#3a3f44")
        MouseArea { anchors.fill: parent }

        Text { x: 20; y: 16; text: qsTr("Діагностика"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            x: parent.width - 56; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }
        Flickable {
            x: 20; y: 64; width: parent.width - 40; height: parent.height - 84
            contentHeight: col.implicitHeight
            clip: true
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 6
                Repeater {
                    model: root._rows
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: modelData.section ? 10 : 0
                        Text {
                            Layout.fillWidth: true
                            text: modelData.section ? modelData.section : modelData.label
                            color: modelData.section ? Theme.d("#6cc4ff") : Theme.d("#c9ced3")
                            font.pixelSize: modelData.section ? 18 : 16; font.bold: !!modelData.section
                        }
                        Text {
                            visible: !modelData.section
                            text: modelData.value !== undefined ? modelData.value : ""
                            color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true
                        }
                    }
                }
            }
        }
    }
}
