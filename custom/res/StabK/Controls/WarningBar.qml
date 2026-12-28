import QtQuick

// Fixed warnings from FlightHealth (limits come from FC parameters). Critical ones blink red.
// Each warning shows for 10 s and then hides (Roman 28.12). It shows again only when its condition
// cleared and came back, or its level changed; numbers in the text (volts, %) do not count as a change.
// While the condition lasts it stays visible in the top bar, ПЕРЕВІРКА and ДІАГН.
Column {
    id: root
    property real s: 1
    property var  health
    property int  showMs: 10000

    spacing: 8 * s

    readonly property var _list: health ? health.warnings : []
    property var  _first: ({})
    property real _now: Date.now()
    function _key(w) { return String(w.text).replace(/[0-9.,%]+/g, "") + "|" + w.level }
    on_ListChanged: {
        const t = Date.now()
        const next = {}
        for (let i = 0; i < _list.length; i++) {
            const k = _key(_list[i])
            next[k] = _first[k] !== undefined ? _first[k] : t
        }
        _first = next
        _now = t
    }
    Timer { interval: 500; repeat: true; running: root._list.length > 0; onTriggered: root._now = Date.now() }

    Repeater {
        model: root.health ? root.health.warnings : []
        Rectangle {
            readonly property bool critical: modelData.level >= 2
            readonly property real since: root._first[root._key(modelData)] !== undefined ? root._first[root._key(modelData)] : root._now
            visible: root._now - since < root.showMs
            anchors.horizontalCenter: parent.horizontalCenter
            width:  lbl.implicitWidth + 48 * root.s
            height: lbl.implicitHeight + 20 * root.s
            radius: 8 * root.s
            color:  critical ? Theme.c("#b4232a") : Theme.c("#8a6a10")
            SequentialAnimation on opacity {
                running: critical
                loops: Animation.Infinite
                NumberAnimation { to: 0.55; duration: 450 }
                NumberAnimation { to: 1.0; duration: 450 }
            }
            Text {
                id: lbl
                anchors.centerIn: parent
                color: Theme.c("#ffffff"); font.pixelSize: 24 * root.s; font.bold: true
                text: modelData.text
            }
        }
    }
}
