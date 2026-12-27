import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Compass calibration (Roman 27.12): the first press opens this card with the poses, the second
// starts the FC's onboard calibration; the end shows the result and a reboot button.
// Which side faces down now is worked out from the FC's roll and pitch, and a pose counts as done
// after 3 s in it while calibrating: a hint only, the FC's own bar decides.
Rectangle {
    id: root
    property var cal            // CompassCal
    property var health         // FlightHealth: the quality scale
    property var vehicle
    signal closed()

    color: Theme.d("#99000000")

    readonly property int _state: cal ? cal.state : 0
    readonly property bool _busy: _state === 1 || _state === 2 || _state === 6

    // poses: which body axis points to the ground
    readonly property var _poses: [
        { key: "level", text: qsTr("Рівно, носом від себе — повільно оберніть на 360°") },
        { key: "right", text: qsTr("Правим боком донизу — оберніть на 360°") },
        { key: "left",  text: qsTr("Лівим боком донизу — оберніть на 360°") },
        { key: "nose",  text: qsTr("Носом донизу — оберніть на 360°") },
        { key: "tail",  text: qsTr("Хвостом донизу (носом догори) — оберніть на 360°") },
        { key: "back",  text: qsTr("Догори дном — оберніть на 360°") }
    ]
    property var _done: ({})
    property string _now: ""
    property string _held: ""
    property int _heldTicks: 0

    function _downSide() {
        if (!vehicle) return ""
        const r = vehicle.roll.rawValue * Math.PI / 180
        const p = vehicle.pitch.rawValue * Math.PI / 180
        if (isNaN(r) || isNaN(p)) return ""
        // gravity in body axes (x forward, y right, z down)
        const gx = -Math.sin(p), gy = Math.sin(r) * Math.cos(p), gz = Math.cos(r) * Math.cos(p)
        const ax = Math.abs(gx), ay = Math.abs(gy), az = Math.abs(gz)
        if (az >= ax && az >= ay) return gz > 0 ? "level" : "back"
        if (ax >= ay) return gx > 0 ? "nose" : "tail"
        return gy > 0 ? "right" : "left"
    }

    Timer {
        interval: 500; repeat: true; running: root.visible
        onTriggered: {
            root._now = root._downSide()
            if (root._state !== 2) { root._held = ""; root._heldTicks = 0; return }
            if (root._now !== root._held) { root._held = root._now; root._heldTicks = 0; return }
            if (++root._heldTicks >= 6 && root._now !== "" && !root._done[root._now]) {
                const d = Object.assign({}, root._done); d[root._now] = true; root._done = d
            }
        }
    }

    on_StateChanged: if (_state === 1) _done = ({})
    onVisibleChanged: if (visible && cal && !_busy) { cal.reset(); _done = ({}) }

    MouseArea { anchors.fill: parent; onClicked: if (!root._busy) root.closed() }

    Rectangle {
        anchors.centerIn: parent
        width:  Math.min(parent.width - 40, 640)
        height: Math.min(parent.height - 40, col.implicitHeight + 64 + 52 + 32)
        radius: 10
        color:  Theme.d("#f00d0f11")
        border.color: Theme.d("#5b5f63")
        MouseArea { anchors.fill: parent }   // swallow clicks

        Text { x: 20; y: 16; text: qsTr("Калібрування компаса"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            visible: !root._busy
            x: parent.width - 60; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }

        // ---------------- buttons ----------------
        RowLayout {
            id: buttons
            x: 20; width: parent.width - 40
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            spacing: 10

            Rectangle {   // second press: start (also "again" after a failure or cancel)
                visible: root._state === 0 || root._state === 4 || root._state === 5
                Layout.fillWidth: true; Layout.preferredHeight: 52; radius: 8
                opacity: root.cal && root.cal.canStart ? 1 : 0.4
                color: startArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                Text {
                    anchors.centerIn: parent; color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true
                    text: root._state === 0 ? qsTr("Почати калібрування") : qsTr("Почати знову")
                }
                MouseArea { id: startArea; anchors.fill: parent; enabled: root.cal && root.cal.canStart; onClicked: root.cal.start() }
            }
            Rectangle {
                visible: root._state === 1 || root._state === 2
                Layout.fillWidth: true; Layout.preferredHeight: 52; radius: 8
                color: cancelArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                Text { anchors.centerIn: parent; text: qsTr("Скасувати"); color: Theme.d("#ffffff"); font.pixelSize: 17 }
                MouseArea { id: cancelArea; anchors.fill: parent; onClicked: root.cal.cancel() }
            }
            Rectangle {
                visible: root._state === 3
                Layout.fillWidth: true; Layout.preferredHeight: 52; radius: 8
                opacity: root.cal && root.cal.canReboot ? 1 : 0.4
                color: rebootArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                Text { anchors.centerIn: parent; text: qsTr("Перезавантажити дрон"); color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true }
                MouseArea { id: rebootArea; anchors.fill: parent; enabled: root.cal && root.cal.canReboot; onClicked: root.cal.reboot() }
            }
            Rectangle {
                visible: !root._busy
                Layout.preferredWidth: 150; Layout.preferredHeight: 52; radius: 8
                color: closeArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                Text { anchors.centerIn: parent; text: qsTr("Закрити"); color: Theme.d("#ffffff"); font.pixelSize: 17 }
                MouseArea { id: closeArea; anchors.fill: parent; onClicked: root.closed() }
            }
        }

        Flickable {
            x: 20; y: 64
            width: parent.width - 40; height: parent.height - 64 - buttons.height - 28
            contentHeight: col.implicitHeight
            clip: true

            ColumnLayout {
                id: col
                width: parent.width
                spacing: 8

                CompassQuality {
                    visible: !root._busy
                    Layout.fillWidth: true; Layout.bottomMargin: 6
                    health: root.health; cal: root.cal
                }
                Text {
                    visible: root._state === 0 || root._state === 5
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 14
                    text: qsTr("Пропелери зняті, дрон роззброєний, батарея підключена. Станьте за 2–3 м від машини, металу, арматури й телефонів. Після «Почати» беріть дрон і обертайте за списком; кожне коло ~5 с. Смуга через ELRS оновлюється раз на секунду, із затримкою. Застигла — обертайте в положеннях без позначки.")
                }

                // ---------------- poses ----------------
                Repeater {
                    model: root._state <= 2 || root._state === 5 ? root._poses : []
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 40
                        radius: 6
                        readonly property bool now: root._now === modelData.key
                        readonly property bool done: !!root._done[modelData.key]
                        color: now ? Theme.d("#1e3a5f") : Theme.d("#1b1e21")
                        border.color: now ? Theme.d("#2563eb") : Theme.d("#3a3f44")
                        Text {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            text: (index + 1) + "."; color: Theme.d("#b8bcc2"); font.pixelSize: 15; font.bold: true
                        }
                        Text {
                            x: 40; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 40 - 90; elide: Text.ElideRight
                            text: modelData.text; color: Theme.d("#ffffff"); font.pixelSize: 15
                        }
                        Text {
                            visible: parent.now && !parent.done
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("зараз"); color: Theme.d("#6cc4ff"); font.pixelSize: 13; font.bold: true
                        }
                        Mark {
                            visible: parent.done
                            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                            kind: "check"; size: 16; color: Theme.d("#5DCAA5")
                        }
                    }
                }

                // ---------------- progress ----------------
                Rectangle {
                    visible: root._state >= 1 && root._state <= 3
                    Layout.fillWidth: true; Layout.preferredHeight: 26; radius: 6
                    color: Theme.d("#1b1e21"); border.color: Theme.d("#3a3f44")
                    Rectangle {
                        x: 2; y: 2; height: parent.height - 4; radius: 4
                        width: Math.max(0, (parent.width - 4) * Math.max(0, root.cal ? root.cal.percent : 0) / 100)
                        color: root._state === 4 ? Theme.d("#E24B4A") : (root._state === 3 ? Theme.d("#5DCAA5") : Theme.d("#2563eb"))
                    }
                    Text {
                        anchors.centerIn: parent; color: Theme.d("#ffffff"); font.pixelSize: 14; font.bold: true
                        text: root.cal && root.cal.percent >= 0 ? root.cal.percent + " %" : qsTr("чекаю даних від польотника…")
                    }
                }
                Repeater {
                    model: root.cal && root.cal.compasses.length > 1 || (root.cal && root._state >= 3 && root.cal.compasses.length > 0)
                           ? root.cal.compasses : []
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 13
                        color: modelData.done ? (modelData.ok ? Theme.d("#5DCAA5") : Theme.d("#E24B4A")) : Theme.d("#c9ced3")
                        text: (root.cal.compasses.length > 1 ? qsTr("Компас %1: ").arg(modelData.id + 1) : qsTr("Компас: "))
                              + (modelData.text ? modelData.text : modelData.percent + " %")
                    }
                }

                Text {
                    visible: text !== ""
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 16; font.bold: root._state >= 3
                    color: root._state === 3 || root._state === 7 ? Theme.d("#5DCAA5")
                         : root._state === 4 ? Theme.d("#E24B4A")
                         : (root.cal && root.cal.staleSec >= 5) ? Theme.d("#EF9F27") : Theme.d("#ffffff")
                    text: root.cal ? root.cal.statusText : ""
                }
                Text {
                    visible: !root._busy && root.cal && (!root.cal.connected || root.cal.armed)
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 14; color: Theme.d("#EF9F27")
                    text: root.cal && !root.cal.connected ? qsTr("Немає зв'язку з дроном") : qsTr("Дрон заармлено: спершу роззброїть")
                }

            }
        }
    }
}
