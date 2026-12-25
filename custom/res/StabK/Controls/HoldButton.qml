import QtQuick

// Button that fires only after being held for holdMs (GUI rule: dangerous actions need a hold).
// A short tap shows a hint instead of acting.
Rectangle {
    id: root

    property string text
    property bool   holdRequired: true
    property int    holdMs:       1000
    property color  accent:       Theme.c("#5DCAA5")
    property bool   busy:         false

    signal activated()

    implicitHeight: label.implicitHeight + 14
    radius:         4
    color:          mouse.pressed ? Theme.c("#ffffff", 0.2) : Theme.c("#ffffff", 0.1)
    border.color:   Theme.c("#ffffff", 0.35)
    border.width:   1
    opacity:        enabled ? 1 : 0.45

    property real _progress: 0

    Rectangle {
        anchors.left:   parent.left
        anchors.top:    parent.top
        anchors.bottom: parent.bottom
        width:          parent.width * root._progress
        radius:         parent.radius
        color:          root.accent
        opacity:        0.45
        visible:        root.holdRequired
    }

    Text {
        id:                 label
        anchors.centerIn:   parent
        width:              parent.width - 8
        horizontalAlignment: Text.AlignHCenter
        wrapMode:           Text.WordWrap
        color:              Theme.c("#f2f2f2")
        font.pixelSize:     13
        text:               root.busy ? qsTr("Чекаю відповідь…") : (hint.running ? qsTr("Утримайте кнопку") : root.text)
    }

    NumberAnimation {
        id:         fill
        target:     root
        property:   "_progress"
        from:       0
        to:         1
        duration:   root.holdMs
        onFinished: {
            if (mouse.pressed) {
                root._progress = 0
                root.activated()
            }
        }
    }

    Timer { id: hint; interval: 1200 }

    MouseArea {
        id:             mouse
        anchors.fill:   parent
        enabled:        !root.busy
        onPressed: {
            if (root.holdRequired) {
                fill.restart()
            }
        }
        onReleased: {
            if (!root.holdRequired) {
                root.activated()
            } else if (root._progress < 1) {
                fill.stop()
                root._progress = 0
                hint.restart()
            }
        }
        onCanceled: { fill.stop(); root._progress = 0 }
    }
}
