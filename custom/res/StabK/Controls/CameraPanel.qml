import QtQuick

import QGroundControl

// Camera and gimbal panel for the two-band camera on its 3-axis gimbal (Big Eye).
//
// The scale is built for this gimbal rather than copied from the servo mount of the other airframe:
//  - its full travel, up as well as down, with the horizon and the nadir marked;
//  - two marks, because a gimbal takes time to get there: the filled one is the angle the camera
//    reports, the hollow one is where it was sent;
//  - a drag sets an angle, while ▲ / ▼ drive the gimbal at a rate for as long as they are held,
//    which is what a pilot needs when looking around at zoom;
//  - "0°" and "−90°" jump to the horizon and straight down.
// The camera follows the airframe's nose, so there is no follow / lock choice here; the readout
// below the scale shows how far the camera is turned off the nose.
Item {
    id: root

    property real s: 1
    property var  cam                       ///< TopotekCamera
    property real pitchMin: -90             ///< deg, straight down
    property real pitchMax: 45              ///< deg, above the horizon
    property alias dragArea: grip           ///< the grip that moves the whole panel

    width:  300 * s
    height: 470 * s

    readonly property bool _online: !!cam && cam.online
    readonly property bool _known:  !!cam && cam.attitudeKnown
    property var rtsp: null                 ///< RtspLink, for the video status line
    readonly property real _pitch:  cam ? cam.pitch : 0
    readonly property real _yaw:    cam ? cam.yaw : 0

    /// Where the camera was sent; NaN while the pilot has not aimed it (or is driving it at a rate)
    property real target: NaN
    readonly property bool _targetShown: !isNaN(target) && Math.abs(target - _pitch) > 1.5

    readonly property real _top: 22 * s
    readonly property real _len: 280 * s
    readonly property real _axis: 92 * s
    function ty(a) { return _top + (pitchMax - a) / (pitchMax - pitchMin) * _len }
    function angleAt(py) {
        const a = pitchMax - (py - _top) / _len * (pitchMax - pitchMin)
        return Math.max(pitchMin, Math.min(pitchMax, a))
    }
    function aim(deg) {
        if (!_online) return
        target = Math.max(pitchMin, Math.min(pitchMax, deg))
        cam.setPitch(target)
    }

    // ------------------------------------------------------------------ scale
    Rectangle {                                     // the travel itself
        x: root._axis; y: root.ty(root.pitchMax)
        width: 3 * root.s; height: root._len
        color: Theme.c("#ffffff")
    }
    Repeater {                                      // ticks every 15°, labelled every 30°
        model: Math.floor((root.pitchMax - root.pitchMin) / 15) + 1
        Item {
            readonly property real a: root.pitchMax - index * 15
            readonly property bool major: Math.abs(a % 30) < 0.01
            Rectangle {
                x: root._axis - (parent.major ? 16 : 9) * root.s
                y: root.ty(parent.a) - 1 * root.s
                width: (parent.major ? 16 : 9) * root.s
                height: 2 * root.s
                color: Theme.c("#c9ced3")
            }
            Text {
                visible: parent.major
                x: root._axis + 12 * root.s
                y: root.ty(parent.a) - height / 2
                text: Math.round(parent.a) + "°"
                color: Theme.c("#c9ced3")
                font.pixelSize: 14 * root.s
            }
        }
    }
    Rectangle {                                     // horizon: the line the pilot aims from
        x: root._axis - 26 * root.s; y: root.ty(0) - 1.5 * root.s
        width: 52 * root.s; height: 3 * root.s
        color: "#f4c430"
    }

    // Distance still to travel, drawn between the two marks
    Rectangle {
        visible: root._targetShown
        x: root._axis - 1 * root.s
        y: Math.min(root.ty(root.target), root.ty(root._pitch))
        width: 5 * root.s
        height: Math.abs(root.ty(root.target) - root.ty(root._pitch))
        color: "#4cc3ff"
        opacity: 0.5
    }
    Rectangle {                                     // where it was sent
        visible: root._targetShown
        x: root._axis - 9 * root.s
        y: root.ty(root.target) - height / 2
        width: 22 * root.s; height: width; radius: width / 2
        color: "transparent"
        border.color: "#4cc3ff"
        border.width: 2.5 * root.s
    }
    Rectangle {                                     // where it is
        x: root._axis - 8 * root.s
        y: root.ty(root._pitch) - height / 2
        width: 20 * root.s; height: width; radius: width / 2
        color: root._known ? "#4cc3ff" : Theme.c("#8b9096")
    }
    Rectangle {                                     // the reading
        y: root.ty(root._pitch) - height / 2
        width: pitchLbl.implicitWidth + 22 * root.s
        height: 42 * root.s
        radius: 8 * root.s
        color: Theme.c("#e6141619")
        Text {
            id: pitchLbl
            anchors.centerIn: parent
            color: Theme.c("#ffffff")
            font.pixelSize: 25 * root.s
            font.bold: true
            text: (root._known ? "" : "~") + Math.round(root._pitch) + "°"
        }
    }
    Text {
        visible: !root._known && root._online
        x: root._axis - 34 * root.s
        y: root.ty(root.pitchMin) + 34 * root.s
        text: qsTr("кут за нашим відліком")
        color: Theme.c("#8b9096")
        font.pixelSize: 13 * root.s
    }

    // A drag anywhere along the scale aims the camera
    MouseArea {
        x: 0; y: 0
        width: root._axis + 56 * root.s
        height: root._top * 2 + root._len
        enabled: root._online
        preventStealing: true
        onPressed: (mouse) => root.aim(root.angleAt(mouse.y))
        onPositionChanged: (mouse) => { if (pressed) root.aim(root.angleAt(mouse.y)) }
    }

    // Everything that sits beside the scale, in one column: laid out by the column itself so
    // the blocks cannot land on top of each other the way hand-placed coordinates did.
    Column {
        id: sideColumn
        x: root._axis + 62 * root.s
        y: root._top
        spacing: 6 * root.s

        // Tilt: holds the gimbal moving while the button is held, which is how a pilot sweeps
        Repeater {
            model: [{ label: "▲", rate: 18 }, { label: "▼", rate: -18 }]
            Rectangle {
                width: 74 * root.s; height: 52 * root.s; radius: 8 * root.s
                opacity: root._online ? 1 : 0.45
                color: tiltMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                border.color: Theme.c("#5b5f63")
                Text {
                    anchors.centerIn: parent
                    text: modelData.label
                    color: Theme.c("#ffffff")
                    font.pixelSize: 24 * root.s
                }
                MouseArea {
                    id: tiltMa
                    anchors.fill: parent
                    enabled: root._online
                    onPressed: { root.target = NaN; root.cam.setRates(modelData.rate, 0) }
                    onReleased: root.cam.stopMotion()
                    onCanceled: root.cam.stopMotion()
                }
            }
        }

        // Turn: the gimbal follows the nose in flight, but on the bench it has to be steerable
        Row {
            spacing: 6 * root.s
            Repeater {
                model: [{ label: "◀", rate: -18 }, { label: "▶", rate: 18 }]
                Rectangle {
                    width: 34 * root.s; height: 44 * root.s; radius: 8 * root.s
                    opacity: root._online ? 1 : 0.45
                    color: panMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                    border.color: Theme.c("#5b5f63")
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Theme.c("#ffffff")
                        font.pixelSize: 18 * root.s
                    }
                    MouseArea {
                        id: panMa
                        anchors.fill: parent
                        enabled: root._online
                        onPressed: root.cam.setRates(0, modelData.rate)
                        onReleased: root.cam.stopMotion()
                        onCanceled: root.cam.stopMotion()
                    }
                }
            }
        }

        // Jump to the horizon or straight down
        Row {
            spacing: 6 * root.s
            Repeater {
                model: [{ label: qsTr("0°"), a: 0 }, { label: "−90°", a: -90 }]
                Rectangle {
                    visible: modelData.a >= root.pitchMin && modelData.a <= root.pitchMax
                    width: 34 * root.s; height: 38 * root.s; radius: 8 * root.s
                    opacity: root._online ? 1 : 0.45
                    color: jumpMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                    border.color: Theme.c("#5b5f63")
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Theme.c("#ffffff")
                        font.pixelSize: 13 * root.s
                        font.bold: true
                    }
                    MouseArea {
                        id: jumpMa
                        anchors.fill: parent
                        enabled: root._online
                        onClicked: root.aim(modelData.a)
                    }
                }
            }
        }

        // Optical zoom, with the magnification the camera reports
        Rectangle {
            width: 74 * root.s; height: 38 * root.s; radius: 8 * root.s
            color: Theme.c("#e6141619")
            border.color: Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: root.cam ? (root.cam.zoomKnown ? "" : "~") + "×" + root.cam.zoom.toFixed(1) : "×1.0"
                color: Theme.c("#ffffff")
                font.pixelSize: 16 * root.s
                font.bold: true
            }
        }
        Row {
            spacing: 6 * root.s
            Repeater {
                model: [{ label: "+", d: 1 }, { label: "−", d: -1 }]
                Rectangle {
                    width: 34 * root.s; height: 38 * root.s; radius: 8 * root.s
                    opacity: root._online ? 1 : 0.45
                    color: zoomMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                    border.color: Theme.c("#5b5f63")
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Theme.c("#ffffff")
                        font.pixelSize: 19 * root.s
                    }
                    MouseArea {
                        id: zoomMa
                        anchors.fill: parent
                        enabled: root._online
                        onPressed: root.cam.zoomStep(modelData.d)
                        onReleased: root.cam.zoomStep(0)
                        onCanceled: root.cam.zoomStep(0)
                    }
                }
            }
        }

        // IR camera zoom (DZM): whole steps, one per press, as before b3665454
        Text {
            text: root.cam ? qsTr("ІЧ ×%1").arg(root.cam.digitalZoom) : ""
            color: Theme.c("#c9ced3")
            font.pixelSize: 12 * root.s
        }
        Row {
            spacing: 6 * root.s
            Repeater {
                model: [{ label: "+", d: 1 }, { label: "−", d: -1 }]
                Rectangle {
                    width: 34 * root.s; height: 32 * root.s; radius: 6 * root.s
                    opacity: root._online ? 1 : 0.45
                    color: dzMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                    border.color: Theme.c("#5b5f63")
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Theme.c("#ffffff")
                        font.pixelSize: 16 * root.s
                    }
                    MouseArea {
                        id: dzMa
                        anchors.fill: parent
                        enabled: root._online
                        onClicked: root.cam.digitalZoomStep(modelData.d)
                    }
                }
            }
        }

        // Thermal palette: the camera steps through its own list, so one button is enough
        Rectangle {
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            opacity: root._online ? 1 : 0.45
            color: palMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
            border.color: Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: qsTr("ГАМА →")
                color: Theme.c("#ffffff")
                font.pixelSize: 12 * root.s
            }
            MouseArea {
                id: palMa
                anchors.fill: parent
                enabled: root._online
                onClicked: root.cam.nextPalette()
            }
        }

        // Day/night. IRC is what switches it; the palette above is IMG - the manufacturer's own
        // command table names them that way, and we had the two the wrong way round until
        // 29.12.2026.
        Rectangle {
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            opacity: root._online ? 1 : 0.45
            color: dnMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
            border.color: Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: qsTr("ДЕНЬ/НІЧ")
                color: Theme.c("#ffffff")
                font.pixelSize: 11 * root.s
            }
            MouseArea {
                id: dnMa
                anchors.fill: parent
                enabled: root._online
                onClicked: root.cam.nextDayNight()
            }
        }

        // Thermal picture proportions: on = 5:4 (thermal is the main view), off = full 16:9
        Rectangle {
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            color: arMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
            border.color: (root.cam && root.cam.irAspect) ? Theme.c("#8bc34a") : Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: (root.cam && root.cam.irAspect) ? qsTr("ІЧ 5:4 ✓") : qsTr("ІЧ 5:4")
                color: Theme.c("#ffffff")
                font.pixelSize: 10 * root.s
            }
            MouseArea {
                id: arMa
                anchors.fill: parent
                enabled: !!root.cam
                onClicked: root.cam.irAspect = !root.cam.irAspect
            }
        }

        // Drops the control link to the camera and opens it again at once
        Rectangle {
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            color: reMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
            border.color: Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: qsTr("ПЕРЕПІДКЛ.")
                color: Theme.c("#ffffff")
                font.pixelSize: 10 * root.s
            }
            MouseArea {
                id: reMa
                anchors.fill: parent
                enabled: !!root.cam
                onClicked: root.cam.reconnect()
            }
        }

        // The camera's own card, over the network
        Rectangle {
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            color: galMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
            border.color: Theme.c("#5b5f63")
            Text {
                anchors.centerIn: parent
                text: qsTr("КАДРИ")
                color: Theme.c("#ffffff")
                font.pixelSize: 12 * root.s
            }
            MouseArea {
                id: galMa
                anchors.fill: parent
                onClicked: root.openMedia()
            }
        }

        // What the video is doing, from the video manager that actually plays it (GStreamer).
        // It used to show our own RTSP client, which is no longer in the video path and kept
        // saying "відео вимкнено" while the picture was on screen (31.12.2026).
        Rectangle {
            readonly property var vm: QGroundControl.videoManager
            readonly property bool live: !!vm && vm.decoding
            width: 74 * root.s; height: 30 * root.s; radius: 6 * root.s
            color: Theme.c("#cc141619")
            border.color: live ? Theme.c("#8bc34a") : Theme.c("#ff8a80")
            Text {
                anchors.fill: parent
                anchors.margins: 3 * root.s
                text: parent.live ? qsTr("ВІДЕО Є") : qsTr("ВІДЕО НЕМАЄ")
                color: Theme.c("#c9ced3")
                font.pixelSize: 10 * root.s
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            MouseArea {                                 // tap to start the video again
                anchors.fill: parent
                onClicked: if (parent.vm) parent.vm.startVideo()
            }
        }

        // Grip: moves the whole panel. It lives at the end of this column rather than at
        // fixed coordinates, where it used to come down on top of the buttons whenever the
        // column grew (29.12.2026).
        Rectangle {
            width: 74 * root.s; height: 26 * root.s; radius: 8 * root.s
            color: Theme.c("#cc141619")
            border.color: Theme.c("#5b5f63")
            GripDots { anchors.centerIn: parent; dot: Math.max(2, 4 * root.s) }
            DragMove { id: grip; target: root }
        }

        // Frame temperature from the camera's own telemetry stream
        Rectangle {
            visible: !!root.cam && root.cam.temperatureKnown
            width: 74 * root.s; height: 52 * root.s; radius: 8 * root.s
            color: Theme.c("#e6141619")
            border.color: Theme.c("#5b5f63")
            Text {                                      // as TOPOTEK V41 shows it: centre, coldest, hottest
                anchors.centerIn: parent
                text: root.cam ? ("C " + root.cam.temperature.toFixed(1) + "°\nL " + root.cam.temperatureMin.toFixed(1)
                                  + "°\nH " + root.cam.temperatureMax.toFixed(1) + "°") : ""
                color: Theme.c("#ffffff")
                font.pixelSize: 11 * root.s
                font.bold: true
                lineHeight: 0.95
            }
        }
    }

    // ------------------------------------------------------------------ photo, recording, SD, layout
    Column {
        x: 0
        // Below both the scale and the column of buttons beside it, whichever reaches lower,
        // so the rows never land on top of the zoom or palette buttons.
        y: Math.max(root._top * 2 + root._len + 26 * root.s, sideColumn.y + sideColumn.height + 14 * root.s)
        spacing: 8 * root.s

        Row {
            spacing: 8 * root.s
            Rectangle {                                     // photo
                width: 138 * root.s; height: 56 * root.s; radius: 8 * root.s
                opacity: root._online ? 1 : 0.45
                color: photoMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                border.color: Theme.c("#5b5f63")
                Text {
                    anchors.centerIn: parent
                    text: qsTr("ФОТО")
                    color: Theme.c("#ffffff")
                    font.pixelSize: 20 * root.s
                    font.bold: true
                }
                MouseArea {
                    id: photoMa
                    anchors.fill: parent
                    enabled: root._online
                    onClicked: root.cam.takePhoto()
                }
            }
            Rectangle {                                     // recording
                id: recBtn
                readonly property bool rec: !!root.cam && root.cam.recording
                width: 150 * root.s; height: 56 * root.s; radius: 8 * root.s
                opacity: root._online ? 1 : 0.45
                color: rec ? Theme.c("#e6b4232a") : (recMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619"))
                border.color: rec ? "#ff5a5f" : Theme.c("#5b5f63")
                Row {
                    anchors.centerIn: parent
                    spacing: 8 * root.s
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16 * root.s; height: width; radius: width / 2
                        color: recBtn.rec ? "#ff5a5f" : Theme.c("#8b9096")
                        SequentialAnimation on opacity {
                            running: recBtn.rec
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.25; duration: 600 }
                            NumberAnimation { to: 1.0;  duration: 600 }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: recBtn.rec ? root._recText : qsTr("ЗАПИС")
                        color: Theme.c("#ffffff")
                        font.pixelSize: 20 * root.s
                        font.bold: true
                    }
                }
                MouseArea {
                    id: recMa
                    anchors.fill: parent
                    enabled: root._online
                    onClicked: root.cam.toggleRecording()
                }
            }
        }

        Row {
            spacing: 8 * root.s
            Rectangle {                                     // SD card in the camera
                id: sdChip
                readonly property int st: root.cam ? root.cam.sdState : 0
                width: 138 * root.s; height: 46 * root.s; radius: 8 * root.s
                color: st === 2 ? Theme.c("#e6b4232a") : Theme.c("#e6141619")
                border.color: st === 2 ? "#ff5a5f" : Theme.c("#5b5f63")
                Row {
                    anchors.centerIn: parent
                    spacing: 7 * root.s
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 11 * root.s; height: width; radius: width / 2
                        color: sdChip.st === 1 ? "#4caf50" : (sdChip.st === 2 ? "#ff5a5f" : "#8b9096")
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: sdChip.st === 1 ? qsTr("SD є") : (sdChip.st === 2 ? qsTr("SD НЕМАЄ") : qsTr("SD ?"))
                        color: Theme.c("#ffffff")
                        font.pixelSize: 17 * root.s
                        font.bold: true
                    }
                }
            }
            Rectangle {                                     // picture layout: day / IR / inset
                width: 150 * root.s; height: 46 * root.s; radius: 8 * root.s
                opacity: root._online ? 1 : 0.45
                color: lensMa.pressed ? Theme.c("#2b3035") : Theme.c("#e6141619")
                border.color: Theme.c("#5b5f63")
                Text {
                    anchors.centerIn: parent
                    text: root._lensText
                    color: Theme.c("#ffffff")
                    font.pixelSize: 17 * root.s
                    font.bold: true
                }
                MouseArea {
                    id: lensMa
                    anchors.fill: parent
                    enabled: root._online
                    onClicked: root.cam.nextLens()
                }
            }
        }

        Text {
            visible: !root._online
            width: 290 * root.s
            wrapMode: Text.WordWrap
            text: root.cam ? qsTr("КАМЕРА: %1").arg(root.cam.status) : qsTr("КАМЕРА: немає")
            color: "#ffbf3a"
            font.pixelSize: 16 * root.s
            font.bold: true
        }
    }


    // ------------------------------------------------------------------ derived text
    readonly property string _lensText: {
        if (!cam) return qsTr("ІЧ/ДЕННА")
        switch (cam.lens) {
        case 0: return qsTr("ДЕННА")
        case 1: return qsTr("ДЕННА + ІЧ")
        case 2: return qsTr("ІЧ + ДЕННА")
        case 3: return qsTr("ІЧ")
        default: return qsTr("ІЧ/ДЕННА")
        }
    }

    // Recording time, counted from the moment the camera reported it had started
    property double _recStart: 0
    /// Asks whoever owns this panel to show the camera's files.
    signal openMedia()

    /// Asks for the video stream again, from the status line.
    signal restartVideo()

    property string _recText: qsTr("ЗАПИС")
    Connections {
        target: root.cam
        function onChanged() {
            if (root.cam.recording && root._recStart === 0) {
                root._recStart = Date.now()
            } else if (!root.cam.recording && root._recStart !== 0) {
                root._recStart = 0
                root._recText = qsTr("ЗАПИС")
            }
        }
    }
    Timer {
        running: !!root.cam && root.cam.recording
        interval: 500
        repeat: true
        onTriggered: {
            const sec = Math.floor((Date.now() - root._recStart) / 1000)
            root._recText = ("0" + Math.floor(sec / 60)).slice(-2) + ":" + ("0" + (sec % 60)).slice(-2)
        }
    }
}
