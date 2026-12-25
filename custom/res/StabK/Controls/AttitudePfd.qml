import QtQuick

// FR-11: compact PFD — semi-transparent sky/ground, pitch ladder (±10/20°), roll scale with
// pointer, fixed aircraft symbol, numeric roll (К) and pitch (Т).
Item {
    id: root
    property real s: 1
    property real roll: 0      ///< degrees, right wing down positive
    property real pitch: 0     ///< degrees, nose up positive

    // Over ELRS attitude comes only ~2 times a second: the picture glides between packets
    // (numbers below stay the raw values)
    property real smoothRoll: roll
    property real smoothPitch: pitch
    Behavior on smoothRoll  { NumberAnimation { duration: 450; easing.type: Easing.OutQuad } }
    Behavior on smoothPitch { NumberAnimation { duration: 450; easing.type: Easing.OutQuad } }

    readonly property real r:       width / 2
    readonly property real pxPerDeg: width / 84          // ±20° sits well inside the circle
    readonly property color skyColor:    Theme.c("#994a8bd0")
    readonly property color groundColor: Theme.c("#997a5a37")
    readonly property color lineColor:   Theme.c("#ffffff")

    // ---- horizon: one canvas clipped to the circle, repainted when roll or pitch change ----
    Canvas {
        id: horizon
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = width, h = height, r = w / 2, k = root.pxPerDeg, s = root.s
            ctx.save()
            ctx.beginPath(); ctx.arc(r, r, r - 1, 0, 2 * Math.PI); ctx.closePath(); ctx.clip()
            ctx.translate(r, r)
            ctx.rotate(-root.smoothRoll * Math.PI / 180)
            var cy = root.smoothPitch * k
            ctx.fillStyle = root.skyColor;    ctx.fillRect(-2 * w, -2 * h + cy, 4 * w, 2 * h)
            ctx.fillStyle = root.groundColor; ctx.fillRect(-2 * w, cy, 4 * w, 2 * h)
            ctx.fillStyle = Theme.c("#ffffff");        ctx.fillRect(-2 * w, cy - 1 * s, 4 * w, 2 * s)
            ctx.font = "bold " + Math.round(10 * s) + "px sans-serif"
            ctx.textBaseline = "middle"
            var marks = [-20, -10, 10, 20]
            for (var i = 0; i < marks.length; i++) {
                var yy = cy - marks[i] * k
                var half = (Math.abs(marks[i]) % 20 === 0 ? 0.24 : 0.16) * w
                ctx.globalAlpha = 0.85
                ctx.fillRect(-half, yy - 1 * s, half * 2, 2 * s)
                ctx.globalAlpha = 1.0
                ctx.lineWidth = 3 * s; ctx.strokeStyle = Theme.c("#000000")
                ctx.strokeText(Math.abs(marks[i]), half + 4 * s, yy)
                ctx.fillText(Math.abs(marks[i]), half + 4 * s, yy)
            }
            ctx.restore()
        }
        Connections {
            target: root
            function onSmoothRollChanged()  { horizon.requestPaint() }
            function onSmoothPitchChanged() { horizon.requestPaint() }
            function onSkyColorChanged() { horizon.requestPaint() }
        }
        onWidthChanged: requestPaint()
    }

    // ---- roll scale (fixed ticks) and pointer (moves with roll) ----
    Repeater {
        model: [-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60]
        Item {
            anchors.fill: parent
            rotation: modelData
            Rectangle {
                x: root.r - width / 2; y: 3 * root.s
                width: 2 * root.s
                height: (modelData % 30 === 0 ? 10 : 6) * root.s
                color: root.lineColor
            }
        }
    }
    Item {   // pointer: triangle at the top of the rotating sky
        anchors.fill: parent
        rotation: -root.smoothRoll
        Canvas {
            x: root.r - 7 * root.s; y: 14 * root.s
            width: 14 * root.s; height: 10 * root.s
            onPaint: {
                var ctx = getContext("2d"); ctx.reset()
                ctx.fillStyle = "#f4c430"
                ctx.beginPath(); ctx.moveTo(width / 2, 0); ctx.lineTo(width, height); ctx.lineTo(0, height); ctx.closePath(); ctx.fill()
            }
        }
    }

    // ---- fixed aircraft symbol ----
    Rectangle { x: root.r - 0.36 * root.width; y: root.r - 1.5 * root.s; width: 0.22 * root.width; height: 3 * root.s; color: "#f4c430"; radius: 1 * root.s }
    Rectangle { x: root.r + 0.14 * root.width; y: root.r - 1.5 * root.s; width: 0.22 * root.width; height: 3 * root.s; color: "#f4c430"; radius: 1 * root.s }
    Rectangle { x: root.r - 3 * root.s; y: root.r - 3 * root.s; width: 6 * root.s; height: 6 * root.s; radius: 3 * root.s; color: "#f4c430" }

    // ---- ring and numbers ----
    Rectangle { anchors.fill: parent; radius: width / 2; color: "transparent"; border.color: Theme.c("#cc0d0f11"); border.width: 3 * root.s }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height - 25 * root.s
        text: qsTr("К %1° · Т %2°").arg(Math.round(root.roll)).arg((root.pitch >= 0 ? "+" : "") + Math.round(root.pitch))
        color: Theme.c("#ffffff"); font.pixelSize: 11 * root.s; font.bold: true
        style: Text.Outline; styleColor: Theme.c("#000000")
    }
}
