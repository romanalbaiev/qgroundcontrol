import QtQuick

// Critical warnings in the centre (GUI rule: noticed within 2 s). Stab-K lost, Pi silent, cruise exit.
Rectangle {
    id: root
    property real s: 1
    property var  vehicle
    property var  stabK
    property var  cruise

    readonly property bool _posMode: vehicle && (vehicle.flightMode === "Position Hold" || vehicle.flightMode === "Loiter"
                                                 || vehicle.flightMode === "PosHold" || vehicle.flightMode === "Auto"
                                                 || vehicle.flightMode === "RTL")
    readonly property string _text: {
        if (!vehicle) return ""
        if (stabK && stabK.positionEnabled && stabK.state === 4) return qsTr("STAB-K: прив'язку втрачено — позиція не передається, польотник перейде в AltHold")
        if (stabK && !stabK.connected && vehicle.armed) return qsTr("STAB-K: немає зв'язку з Pi")
        if (stabK && stabK.ffcFreeze && stabK.sendingPosition) return qsTr("STAB-K: калібрування тепловізора")
        if (_posMode && stabK && !stabK.sendingPosition && vehicle.armed) return qsTr("Режим %1 без позиції Stab-K").arg(vehicle.flightMode)
        if (cruise && cruise.state === 2) return qsTr("КРУЇЗ: вихід")
        return ""
    }
    readonly property bool _critical: stabK && ((stabK.positionEnabled && stabK.state === 4) || (!stabK.connected && vehicle && vehicle.armed))

    // Shows for 10 s, then hides until the text or level changes (Roman 28.12); the STAB-K chip in the top bar stays
    readonly property string _key: _text.replace(/[0-9.,%]+/g, "") + (_critical ? "|2" : "|1")
    property bool _expired: false
    on_KeyChanged: { _expired = false; expire.restart() }
    Component.onCompleted: expire.restart()
    Timer { id: expire; interval: 10000; onTriggered: root._expired = true }

    visible: _text !== "" && !_expired
    width:   lbl.implicitWidth + 48 * s
    height:  lbl.implicitHeight + 24 * s
    radius:  8 * s
    color:   _critical ? Theme.c("#b4232a") : Theme.c("#8a6a10")

    SequentialAnimation on opacity {
        running: root.visible && root._critical
        loops: Animation.Infinite
        NumberAnimation { to: 0.55; duration: 450 }
        NumberAnimation { to: 1.0; duration: 450 }
    }
    Text {
        id: lbl
        anchors.centerIn: parent
        color: Theme.c("#ffffff"); font.pixelSize: 24 * root.s; font.bold: true
        text: root._text
    }
}
