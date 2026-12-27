import QtQuick
import QtQuick.Layouts

// Pre-flight check on one screen (GUI spec: ≤ 3 min). Automatic items come from telemetry and
// FC parameters (FlightHealth.checks); manual items are ticked by the pilot for this session.
Rectangle {
    id: root
    property var health
    property var compassCal
    signal closed()

    color: Theme.d("#99000000")

    readonly property var _manual: [
        qsTr("Пропелери за напрямком: передній-правий і задній-лівий — CCW, задній-правий і передній-лівий — CW"),
        qsTr("Failsafe пульта перевірено (пульт вимкнено → роззброєння / LAND)"),
        qsTr("Зона зльоту вільна, люди на безпечній відстані")
    ]
    property var _ticked: [false, false, false]

    readonly property int _bad: {
        var n = 0
        var c = health ? health.checks : []
        for (var i = 0; i < c.length; i++) if (c[i].state === 0) n++
        for (var j = 0; j < _ticked.length; j++) if (!_ticked[j]) n++
        return n
    }

    MouseArea { anchors.fill: parent }   // modal

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 760)
        height: Math.min(parent.height - 40, 760)
        radius: 10
        color: Theme.d("#16191c")
        border.color: Theme.d("#3a3f44")

        Text { x: 20; y: 16; text: qsTr("Передпольотна перевірка"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            x: parent.width - 56; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }
        Rectangle {
            x: 20; y: 56; width: parent.width - 40; height: 40; radius: 6
            color: root._bad === 0 ? Theme.d("#1d5c34") : Theme.d("#5c4a12")
            Text {
                anchors.centerIn: parent; color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true
                text: root._bad === 0 ? qsTr("Усе перевірено — можна злітати")
                                      : qsTr("Залишилось пунктів: %1").arg(root._bad)
            }
        }

        Flickable {
            x: 20; y: 108; width: parent.width - 40; height: parent.height - 128
            contentHeight: col.implicitHeight
            clip: true
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 8

                Text { text: qsTr("Автоматично"); color: Theme.d("#6cc4ff"); font.pixelSize: 18; font.bold: true }
                Repeater {
                    model: root.health ? root.health.checks : []
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Item {
                            Layout.preferredWidth: 28; Layout.preferredHeight: 24
                            Mark {
                                anchors.centerIn: parent; visible: modelData.state === 0 || modelData.state === 1; size: 18
                                kind: modelData.state === 1 ? "check" : "cross"
                                color: modelData.state === 1 ? Theme.d("#3fc173") : Theme.d("#e5484d")
                            }
                            Text {
                                anchors.centerIn: parent; visible: modelData.state !== 0 && modelData.state !== 1
                                text: "!"; color: "#f4c430"; font.pixelSize: 22; font.bold: true
                            }
                        }
                        Text { Layout.preferredWidth: 300; text: modelData.label; color: Theme.d("#e8e8e8"); font.pixelSize: 16; wrapMode: Text.WordWrap }
                        Text { Layout.fillWidth: true; text: modelData.detail; color: Theme.d("#c9ced3"); font.pixelSize: 15; wrapMode: Text.WordWrap }
                    }
                }

                Text { text: qsTr("Компас"); color: Theme.d("#6cc4ff"); font.pixelSize: 18; font.bold: true; Layout.topMargin: 10 }
                CompassQuality { Layout.fillWidth: true; health: root.health; cal: root.compassCal }

                Text { text: qsTr("Вручну"); color: Theme.d("#6cc4ff"); font.pixelSize: 18; font.bold: true; Layout.topMargin: 10 }
                Repeater {
                    model: root._manual
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.max(48, manualLbl.implicitHeight + 16)
                        radius: 6
                        color: root._ticked[index] ? Theme.d("#1d3b28") : Theme.d("#24282c")
                        border.color: Theme.d("#5b5f63")
                        Mark {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            visible: !!root._ticked[index]; kind: "check"; size: 18; color: Theme.d("#3fc173")
                        }
                        Text {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            visible: !root._ticked[index]
                            text: "○"; color: Theme.d("#c9ced3"); font.pixelSize: 22; font.bold: true
                        }
                        Text {
                            id: manualLbl
                            x: 48; width: parent.width - 60; anchors.verticalCenter: parent.verticalCenter
                            text: modelData; color: Theme.d("#e8e8e8"); font.pixelSize: 16; wrapMode: Text.WordWrap
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: { var t = root._ticked.slice(); t[index] = !t[index]; root._ticked = t }
                        }
                    }
                }
            }
        }
    }
}
