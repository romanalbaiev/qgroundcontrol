import QtQuick
import QtLocation
import QtPositioning

// The pilot's marks on the fly map (main or PiP): magenta square with a dot and the name.
// Items are created on the map itself, as QGC does for its own handles, and rebuilt when the list changes.
Item {
    id: root
    property var mapControl
    property var book

    property var _items: []

    function rebuild() {
        for (let i = 0; i < _items.length; i++) {
            if (_items[i].mapRef) {
                _items[i].mapRef.removeMapItem(_items[i])
            }
            _items[i].destroy()
        }
        _items = []
        if (!mapControl || !book) {
            return
        }
        const list = book.marks
        const made = []
        for (let j = 0; j < list.length; j++) {
            const it = markComp.createObject(mapControl, {
                coordinate: QtPositioning.coordinate(list[j].lat, list[j].lon),
                name: list[j].name,
                mapRef: mapControl
            })
            if (it) {
                mapControl.addMapItem(it)
                made.push(it)
            }
        }
        _items = made
    }

    onMapControlChanged: rebuild()
    onBookChanged: rebuild()
    Component.onCompleted: rebuild()
    Component.onDestruction: { _items.forEach(function(it) { if (it.mapRef) it.mapRef.removeMapItem(it); it.destroy() }); _items = [] }

    Connections {
        target: root.book
        function onChanged() { root.rebuild() }
    }

    Component {
        id: markComp
        MapQuickItem {
            id: mq
            property string name
            property var    mapRef
            anchorPoint.x: 11
            anchorPoint.y: 11
            z: 2000
            sourceItem: Item {
                width: 22; height: 22
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"; border.color: "#ff5ce1"; border.width: 3
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 6; height: 6; radius: 3; color: "#ff5ce1"
                }
                Rectangle {
                    x: 26; y: 0
                    width: nameText.implicitWidth + 10; height: nameText.implicitHeight + 4
                    radius: 3; color: "#cc0d0f11"
                    Text {
                        id: nameText
                        anchors.centerIn: parent
                        text: mq.name; color: "#ff5ce1"; font.pixelSize: 14; font.bold: true
                    }
                }
            }
        }
    }
}
