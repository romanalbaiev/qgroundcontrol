import QtQuick
import QtQuick.Layouts

import "StabKStyle.js" as Style

// Stab-K status and controls (top right of the fly view)
Rectangle {
    id: root

    property var  stabK
    property bool vehicleConnected: false
    property bool armed: false
    property bool collapsed: false     ///< only the state and the lock quality
    signal toggleCollapsed()
    signal openSettings()
    signal pickTakeoff()
    signal pickDrone()

    readonly property bool _link: stabK && stabK.connected
    readonly property real _qmin: {
        if (!stabK) return 0.5
        var s = stabK.settings
        for (var i = 0; i < s.length; i++) {
            if (s[i].name === "SK_QMIN") return s[i].value
        }
        return 0.5
    }

    implicitHeight: col.implicitHeight + 16
    radius:         8
    color:          Qt.rgba(0.04, 0.05, 0.055, 0.82)

    // Drag on the free area (labels, background) to move the panel; buttons keep their clicks
    property alias dragArea: drag
    DragMove { id: drag }

    component Lbl: Text { color: "#b8bcc2"; font.pixelSize: 12 }
    component Val: Text { color: "#f2f2f2"; font.pixelSize: 13 }

    ColumnLayout {
        id:                 col
        anchors.left:       parent.left
        anchors.right:      parent.right
        anchors.top:        parent.top
        anchors.margins:    8
        spacing:            6

        RowLayout {
            Layout.fillWidth: true
            Text { text: "Stab-K"; color: "#f2f2f2"; font.pixelSize: 14; font.bold: true }
            Item { Layout.fillWidth: true }
            Rectangle {     // collapse / expand
                implicitWidth: 26; implicitHeight: 20; radius: 4
                color: foldArea.pressed ? "#3a3f44" : "#24282c"
                Text { anchors.centerIn: parent; color: "#ffffff"; font.pixelSize: 12; text: root.collapsed ? "▼" : "▲" }
                MouseArea { id: foldArea; anchors.fill: parent; anchors.margins: -6; onClicked: root.toggleCollapsed() }
            }
            Rectangle {
                radius:         4
                color:          root.stabK ? Style.stateColor(root.stabK.state, root.stabK.sendingPosition) : "#5E5E5E"
                implicitWidth:  stateLabel.implicitWidth + 12
                implicitHeight: stateLabel.implicitHeight + 4
                Text {
                    id:                 stateLabel
                    anchors.centerIn:   parent
                    color:              "#ffffff"
                    font.pixelSize:     12
                    font.bold:          true
                    text:               root.stabK ? root.stabK.stateText : ""
                }
            }
        }

        Lbl { text: qsTr("Якість прив'язки"); visible: root._link }
        Rectangle {
            Layout.fillWidth:   true
            height:             6
            radius:             3
            color:              Qt.rgba(1, 1, 1, 0.15)
            visible:            root._link
            Rectangle {
                width:  parent.width * (root.stabK ? root.stabK.quality / 100 : 0)
                height: parent.height
                radius: 3
                color:  root.stabK ? Style.qualityColor(root.stabK.quality, root._qmin) : "transparent"
            }
            Rectangle { // threshold mark SK_QMIN
                x:      parent.width * root._qmin
                width:  2
                height: parent.height + 4
                y:      -2
                color:  "#ffffff"
            }
        }

        GridLayout {
            Layout.fillWidth:   true
            columns:            2
            columnSpacing:      8
            rowSpacing:         2
            visible:            root._link && !root.collapsed

            Lbl { text: qsTr("Режим") }
            Val { text: root.stabK && root.stabK.highAltMode ? qsTr("Опорний кадр") : qsTr("Кадр-до-кадру") }
            Lbl { text: qsTr("Позиція в EKF") }
            Val {
                text:  root.stabK && root.stabK.sendingPosition ? qsTr("передається") : qsTr("не передається")
                color: root.stabK && root.stabK.sendingPosition ? "#5DCAA5" : "#f2f2f2"
            }
            Lbl { text: qsTr("Похибка") }
            Val { text: root.stabK && !isNaN(root.stabK.hAcc) ? "±" + root.stabK.hAcc.toFixed(1) + " м" : "—" }
            Lbl { text: qsTr("Кадри") }
            Val { text: root.stabK ? root.stabK.fps + qsTr(" к/с") : "" }
            Lbl { text: qsTr("Pi") }
            Val {
                text:  root.stabK ? root.stabK.cpuTemp + " °C" : ""
                color: root.stabK && root.stabK.cpuTemp >= 75 ? "#EF9F27" : "#f2f2f2"
            }
            Lbl { text: qsTr("Точка відліку"); visible: root.stabK && !root.stabK.originSet }
            Val { text: qsTr("не задана"); color: "#EF9F27"; visible: root.stabK && !root.stabK.originSet }
        }

        Text {
            Layout.fillWidth:   true
            visible:            !root._link && !root.collapsed
            wrapMode:           Text.WordWrap
            color:              "#b8bcc2"
            font.pixelSize:     12
            text:               root.vehicleConnected
                                ? qsTr("Pi не відповідає. Перевірте живлення Pi, UART до польотника і SERIAL-порт.")
                                : qsTr("Немає підключення до дрона.")
        }

        HoldButton {
            Layout.fillWidth:   true
            visible:            root._link && !root.collapsed
            busy:               root.stabK && root.stabK.commandPending
            accent:             root.stabK && root.stabK.positionEnabled ? "#E24B4A" : "#5DCAA5"
            text:               root.stabK && root.stabK.positionEnabled
                                ? qsTr("Вимкнути позицію (утримати)")
                                : qsTr("Увімкнути позицію (утримати)")
            onActivated:        root.stabK.positionEnabled ? root.stabK.disable() : root.stabK.enable()
        }

        HoldButton {
            Layout.fillWidth:   true
            visible:            root._link && !root.collapsed
            holdRequired:       false
            busy:               root.stabK && root.stabK.commandPending
            text:               qsTr("Новий опорний кадр")
            onActivated:        root.stabK.resetReference()
        }

        RowLayout {
            Layout.fillWidth:   true
            visible:            !root.collapsed
            spacing:            6
            HoldButton {
                Layout.fillWidth:   true
                holdRequired:       false
                enabled:            root.vehicleConnected && !root.armed
                text:               qsTr("Точка зльоту")
                onActivated:        root.pickTakeoff()
            }
            HoldButton {
                Layout.fillWidth:   true
                holdRequired:       false
                enabled:            root._link
                text:               qsTr("Дрон тут")
                onActivated:        root.pickDrone()
            }
        }

        HoldButton {    // GPS on the Pi is only a hint: one deliberate hold, only after 30 s of agreement
            Layout.fillWidth:   true
            visible:            root.stabK && root.stabK.gpsReported && !root.collapsed
            enabled:            root.stabK && root.stabK.gpsState === 1 && root.stabK.gpsOkSeconds >= 30
            accent:             "#f4c430"
            text:               root.stabK && root.stabK.gpsState === 1
                                ? qsTr("GPS → «Дрон тут» (узгоджено %1 с)").arg(root.stabK.gpsOkSeconds)
                                : qsTr("GPS → «Дрон тут» недоступно")
            onActivated:        root.stabK.useGpsAsPosition()
        }

        HoldButton {
            Layout.fillWidth:   true
            visible:            !root.collapsed
            holdRequired:       false
            text:               qsTr("Налаштування")
            onActivated:        root.openSettings()
        }

        Text {
            Layout.fillWidth:   true
            visible:            root.stabK && root.stabK.lastMessage !== "" && !root.collapsed
            wrapMode:           Text.WordWrap
            color:              "#b8bcc2"
            font.pixelSize:     11
            text:               root.stabK ? root.stabK.lastMessage : ""
        }
    }
}
