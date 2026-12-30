import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtPositioning

// The pilot's marks (Roman 30.12): add by tapping the map or by typing coordinates, rename, delete.
// They live only in the app; the map and the video show them with their distance from the drone.
Rectangle {
    id: root
    property var book
    property var vehicle
    signal closed()
    signal pickOnMap()

    color: Theme.d("#99000000")

    property int    _deleteAsk: -1
    property string _error: ""

    function fmtDist(m) { return m >= 1000 ? (m / 1000).toFixed(2) + qsTr(" км") : Math.round(m) + qsTr(" м") }
    function distanceTo(lat, lon) {
        if (!vehicle || !vehicle.coordinate || !vehicle.coordinate.isValid) return NaN
        return vehicle.coordinate.distanceTo(QtPositioning.coordinate(lat, lon))
    }
    function addTyped() {
        const r = book.parseCoordinates(coordField.text)
        if (!r.ok) { _error = r.error; return }
        if (book.add(r.lat, r.lon, nameField.text) < 0) { _error = qsTr("Не більше %1 міток").arg(book.maxCount); return }
        _error = ""; coordField.text = ""; nameField.text = ""
    }

    onVisibleChanged: { _deleteAsk = -1; _error = "" }

    MouseArea { anchors.fill: parent; onClicked: root.closed() }

    // Text box in the dialog's look
    component Field: TextField {
        Layout.preferredHeight: 44
        color: Theme.d("#ffffff"); font.pixelSize: 16
        placeholderTextColor: Theme.d("#7d8389")
        background: Rectangle { radius: 6; color: Theme.d("#1b1e21"); border.color: parent.activeFocus ? Theme.d("#2563eb") : Theme.d("#5b5f63") }
    }
    component Btn: Rectangle {
        property string text
        property color  fill: Theme.d("#2563eb")
        signal clicked()
        Layout.preferredHeight: 44
        Layout.preferredWidth: btnText.implicitWidth + 28
        radius: 8
        opacity: enabled ? 1 : 0.4
        color: btnArea.pressed ? Qt.darker(fill, 1.2) : fill
        Text { id: btnText; anchors.centerIn: parent; text: parent.text; color: Theme.d("#ffffff"); font.pixelSize: 15; font.bold: true }
        MouseArea { id: btnArea; anchors.fill: parent; onClicked: parent.clicked() }
    }

    Rectangle {
        anchors.centerIn: parent
        width:  Math.min(parent.width - 40, 640)
        height: Math.min(parent.height - 40, 720)
        radius: 10
        color:  Theme.d("#f00d0f11")
        border.color: Theme.d("#5b5f63")
        MouseArea { anchors.fill: parent }   // swallow clicks

        Text { x: 20; y: 16; text: qsTr("Мітки"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            x: parent.width - 60; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }

        Flickable {
            x: 20; y: 64
            width: parent.width - 40; height: parent.height - 80
            contentHeight: col.implicitHeight
            clip: true

            ColumnLayout {
                id: col
                width: parent.width
                spacing: 10

                Text {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                    text: qsTr("Мітки зберігаються лише в застосунку (і у файлі налаштувань): на дрон нічого не йде, канал ELRS не навантажують. На мапі їх видно завжди, на відео — коли відома позиція дрона; ті, що поза кадром, — стрілкою біля краю. Точність на відео залежить від позиції дрона, курсу й кута камери.")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Btn {
                        text: qsTr("Додати на мапі")
                        enabled: root.book && root.book.count < root.book.maxCount
                        onClicked: root.pickOnMap()
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        color: Theme.d("#b8bcc2"); font.pixelSize: 13
                        text: root.book ? qsTr("%1 з %2").arg(root.book.count).arg(root.book.maxCount) : ""
                    }
                }

                Text { text: qsTr("Або за координатами (градуси, як на мапах):"); color: Theme.d("#e8e8e8"); font.pixelSize: 15 }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Field {
                        id: coordField
                        Layout.fillWidth: true
                        placeholderText: qsTr("48.45671, 35.01234")
                        inputMethodHints: Qt.ImhPreferNumbers | Qt.ImhNoPredictiveText
                        onAccepted: root.addTyped()
                    }
                    Field {
                        id: nameField
                        Layout.preferredWidth: 130
                        placeholderText: qsTr("назва")
                        maximumLength: 20
                        onAccepted: root.addTyped()
                    }
                    Btn { text: qsTr("Додати"); enabled: coordField.text.trim() !== ""; onClicked: root.addTyped() }
                }
                Text {
                    visible: root._error !== ""
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: root._error; color: Theme.d("#E24B4A"); font.pixelSize: 13
                }

                Text {
                    visible: root.book && root.book.count === 0
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: qsTr("Міток ще немає."); color: Theme.d("#7d8389"); font.pixelSize: 14
                }

                Repeater {
                    model: root.book ? root.book.marks : []
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 64
                        radius: 8
                        color: Theme.d("#1b1e21")
                        border.color: Theme.d("#3a3f44")

                        Rectangle {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            width: 20; height: 20; color: "transparent"; border.color: "#ff5ce1"; border.width: 3
                            Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#ff5ce1" }
                        }
                        Column {
                            x: 46; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 46 - del.width - 20
                            spacing: 2
                            TextInput {
                                width: parent.width
                                text: modelData.name
                                color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true
                                maximumLength: 20
                                selectByMouse: true
                                onEditingFinished: if (text !== modelData.name) root.book.rename(index, text)
                            }
                            Text {
                                width: parent.width; elide: Text.ElideRight; color: Theme.d("#b8bcc2"); font.pixelSize: 13
                                readonly property real d: root.distanceTo(modelData.lat, modelData.lon)
                                text: modelData.lat.toFixed(5) + ", " + modelData.lon.toFixed(5)
                                      + (isNaN(d) ? "" : qsTr(" · від дрона %1").arg(root.fmtDist(d)))
                            }
                        }
                        Btn {
                            id: del
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            width: 120; height: 44
                            fill: root._deleteAsk === index ? Theme.d("#b91c1c") : Theme.d("#3a3f44")
                            text: root._deleteAsk === index ? qsTr("Видалити?") : qsTr("Видалити")
                            onClicked: {
                                if (root._deleteAsk === index) { root._deleteAsk = -1; root.book.remove(index) }
                                else root._deleteAsk = index
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 10 }
            }
        }
    }
}
