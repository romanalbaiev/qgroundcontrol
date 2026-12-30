import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.FlightMap

import StabK.Controls

// Stab-K GCS fly view overlay. Layout follows boards B/D of the GUI spec (1920-px board, scaled by osdScale):
// top bar, battery forecast, heading tape with ДІМ, efficiency bar (left), Stab-K panel (top right, the
// former camera PiP slot), O3 tilt scale (right), attitude + motors (bottom right), bottom bar.
Item {
    id: _root

    property var parentToolInsets
    property var totalToolInsets: _toolInsets
    property var mapControl

    readonly property real osdScale: Math.max(0.35, Math.min(width / 1920, height / 1140)) * (_ui ? _ui.osdScalePct / 100 : 1)
    readonly property real s: osdScale

    property var  _vehicle:   QGroundControl.multiVehicleManager.activeVehicle
    property var  _stabK:     QGroundControl.corePlugin.stabK
    property var  _eff:       QGroundControl.corePlugin.efficiency
    property var  _cruise:    QGroundControl.corePlugin.cruise
    property var  _stabLand:  QGroundControl.corePlugin.stabLand
    property var  _ret:       QGroundControl.corePlugin.stabReturn
    property var  _nav:       QGroundControl.corePlugin.nav
    property var  _power:     QGroundControl.corePlugin.power
    property var  _health:    QGroundControl.corePlugin.health
    property var  _ui:        QGroundControl.corePlugin.ui
    property var  _cam:       QGroundControl.corePlugin.camera
    property var  _media:     QGroundControl.corePlugin.media
    property var  _rtsp:      QGroundControl.corePlugin.rtsp
    property bool _videoOn:   false
    // Elements switched off in settings («Елементи екрана»)
    function shown(key) { return !_ui || _ui.hiddenItems.indexOf(key) < 0 }
    // A reading whose own message is overdue is dimmed (FlightHealth.staleItems)
    function dimFor(item) { return _health && _health.staleItems.indexOf(item) >= 0 ? 0.4 : 1.0 }
    property string _demoBg:  QGroundControl.corePlugin.demoBackground
    // Video is the main view: QGC's own stream or the USB capture card (UsbVideo, Android), and the map is not full
    property var  _usbVideo:  QGroundControl.corePlugin.usbVideo
    property bool _videoMain: _demoBg !== "" || (mapControl && mapControl.pipState.state !== mapControl.pipState.fullState
                                                 && (QGroundControl.videoManager.hasVideo || (!!_usbVideo && _usbVideo.active)))

    // Dragged panels: stored fraction of the free area, or the default place (-1)
    function placeX(key, item, def) {
        const rev = _ui ? _ui.layoutRevision : 0
        const f = _ui ? _ui.posX(key) : -1
        return f >= 0 ? f * (width - item.width * item.scale) : def
    }
    function placeY(key, item, def) {
        const rev = _ui ? _ui.layoutRevision : 0
        const f = _ui ? _ui.posY(key) : -1
        return f >= 0 ? f * (height - item.height * item.scale) : def
    }
    function docked(key) {
        const rev = _ui ? _ui.layoutRevision : 0
        return !_ui || _ui.posX(key) < 0
    }

    // Insets from the default places: panels the pilot moved away do not reshape QGC's own widgets
    QGCToolInsets {
        id:                     _toolInsets
        leftEdgeTopInset:       Math.max(parentToolInsets.leftEdgeTopInset, efficiencyBar.defX + efficiencyBar.width)
        leftEdgeCenterInset:    leftEdgeTopInset
        leftEdgeBottomInset:    parentToolInsets.leftEdgeBottomInset
        rightEdgeTopInset:      _root.width - cameraPanel.defX
        rightEdgeCenterInset:   _root.width - cameraPanel.defX
        rightEdgeBottomInset:   _root.width - pfd.defX
        topEdgeLeftInset:       180 * s
        topEdgeCenterInset:     180 * s
        topEdgeRightInset:      180 * s
        bottomEdgeLeftInset:    Math.max(parentToolInsets.bottomEdgeLeftInset, 60 * s)
        bottomEdgeCenterInset:  60 * s
        bottomEdgeRightInset:   _root.height - motors.defY
    }

    // Demo / training: a still image in place of the O3 video
    Image {
        anchors.fill:   parent
        visible:        _root._demoBg !== ""
        source:         _root._demoBg
        fillMode:       Image.PreserveAspectCrop
    }

    // Route points and ДІМ projected onto the video (under the strips)
    VideoMarkers {
        anchors.fill:   parent
        visible:        _root._videoMain && _root.shown("markers")
        s:              _root.s
        nav:            _root._nav
        topLimit:       180 * _root.s
        bottomLimit:    _root.height - 60 * _root.s
    }

    FlightStrip {
        anchors.fill:   parent
        s:              _root.s
        vehicle:        _root._vehicle
        stabK:          _root._stabK
        cruise:         _root._cruise
        stabLand:       _root._stabLand
        nav:            _root._nav
        power:          _root._power
        health:         _root._health
        ui:             _root._ui
        videoMain:      _root._videoMain
        onOpenPreflight:   preflight.visible = true
        onOpenDiag:        diag.visible = true
        onOpenBatteries:   batteryDialog.visible = true
        onCruiseEngage:    _root._cruise.engage()
        onCruiseDisengage: _root._cruise.disengage()
    }

    EfficiencyBar {
        id:     efficiencyBar
        visible: _root.shown("efficiency")
        readonly property real defX: Math.max(20 * _root.s, (_root.parentToolInsets ? _root.parentToolInsets.leftEdgeTopInset : 0) + 10 * _root.s)
        readonly property real defY: 200 * _root.s
        function place() {
            x = Qt.binding(function() { return _root.placeX("efficiency", efficiencyBar, defX) })
            y = Qt.binding(function() { return _root.placeY("efficiency", efficiencyBar, defY) })
        }
        Component.onCompleted: place()
        DragMove { ui: _root._ui; key: "efficiency" }
        s:      _root.s
        eff:    _root._eff
    }

    // The stabilisation panel of this airframe will stand here, once its module has a protocol.
    // The Stab-K panel that used to sit in this slot belonged to the other aircraft.

    // Settings, always reachable from the flight screen
    Rectangle {
        anchors.right:  parent.right
        anchors.rightMargin: 18 * _root.s
        y:              76 * _root.s
        width:          setLbl.width + 28 * _root.s
        height:         40 * _root.s
        radius:         8 * _root.s
        color:          setArea.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
        border.color:   Theme.c("#5b5f63")
        Text { id: setLbl; anchors.centerIn: parent; text: qsTr("Налаштування"); color: Theme.c("#ffffff"); font.pixelSize: 16 * _root.s }
        MouseArea { id: setArea; anchors.fill: parent; onClicked: settings.visible = true }
    }

    // Camera and gimbal: tilt scale, magnification, photo, recording, SD card, picture layout.
    // This airframe's camera hangs on the network, so the panel talks to it directly.
    CameraPanel {
        id:                 cameraPanel
        visible:            _root.shown("camera")
        scale:              _root.s
        transformOrigin:    Item.TopLeft
        s:                  1
        cam:                _root._cam
        rtsp:               _root._rtsp
        readonly property real defX: _root.width - width * scale - 18 * _root.s
        readonly property real defY: 126 * _root.s
        function place() {
            x = Qt.binding(function() { return _root.placeX("camera", cameraPanel, defX) })
            y = Qt.binding(function() { return _root.placeY("camera", cameraPanel, defY) })
        }
        Component.onCompleted: place()
        dragArea.ui:        _root._ui
        dragArea.key:       "camera"
        onOpenMedia:        mediaDialog.visible = true
        onRestartVideo: {
            if (_root._rtsp && _root._cam) {
                _root._rtsp.stop()
                _root._rtsp.start(_root._cam.streamUrl)
                toast.show(qsTr("Прошу камеру про відео ще раз"))
            }
        }
    }

    // The camera's own card over the network: stills and recordings, listed and fetched here
    // rather than by pulling the card. Opened from the camera panel.
    CameraMediaDialog {
        id:         mediaDialog
        visible:    false
        media:      _root._media
        s:          _root.s
        width:      Math.min(520 * _root.s, _root.width - 40 * _root.s)
        height:     Math.min(470 * _root.s, _root.height - 60 * _root.s)
        x:          (_root.width - width) / 2
        y:          (_root.height - height) / 2
        z:          200
        onClosed:   visible = false
    }

    // Motor outputs and the attitude indicator (FR-11): separate, each dragged on its own
    MotorsPanel {
        id:                     motors
        visible:                _root.shown("motors")
        opacity:                _root.dimFor("servo")
        readonly property real defX: _root.width - width - 25 * _root.s
        readonly property real defY: _root.height - height - 86 * _root.s
        function place() {
            x = Qt.binding(function() { return _root.placeX("motors", motors, defX) })
            y = Qt.binding(function() { return _root.placeY("motors", motors, defY) })
        }
        Component.onCompleted: place()
        DragMove { ui: _root._ui; key: "motors" }
        s:                      _root.s
        eff:                    _root._eff
    }

    AttitudePfd {
        id:     pfd
        visible: _root.shown("pfd")
        opacity: _root.dimFor("attitude")
        readonly property real k: _root._ui ? _root._ui.pfdScalePct / 100 : 1   // own size («Розмір авіагоризонту»)
        width:  160 * _root.s * k
        height: width
        readonly property real defX: motors.defX - width - 12 * _root.s
        readonly property real defY: motors.defY + (motors.height - height) / 2
        function place() {
            x = Qt.binding(function() { return _root.placeX("pfd", pfd, defX) })
            y = Qt.binding(function() { return _root.placeY("pfd", pfd, defY) })
        }
        Component.onCompleted: place()
        DragMove { ui: _root._ui; key: "pfd" }
        s:      _root.s * k
        roll:   _root._vehicle ? _root._vehicle.roll.rawValue : 0
        pitch:  _root._vehicle ? _root._vehicle.pitch.rawValue : 0
    }

    // Critical and caution messages in the centre: FC/link warnings first, then Stab-K
    Column {
        anchors.horizontalCenter:   parent.horizontalCenter
        y:                          196 * _root.s
        spacing:                    8 * _root.s
        WarningBar {
            anchors.horizontalCenter: parent.horizontalCenter
            s:      _root.s
            health: _root._health
        }
    }

    // Short confirmations / errors from commands (FR-88)
    Rectangle {
        id: toast
        property string text: ""
        property int    level: 0       // 0 plain, 1 yellow, 2 red (texts of stabret.lua)
        anchors.horizontalCenter: parent.horizontalCenter
        y: 330 * _root.s
        visible: text !== ""
        width: toastLbl.implicitWidth + 40 * _root.s; height: toastLbl.implicitHeight + 20 * _root.s
        radius: 8 * _root.s
        color: level === 2 ? Theme.c("#e6b4232a") : level === 1 ? Theme.c("#e68a6a10") : Theme.c("#e6191c1f")
        border.color: Theme.c("#5b5f63")
        Text { id: toastLbl; anchors.centerIn: parent; color: Theme.c("#ffffff"); font.pixelSize: 20 * _root.s; text: toast.text }
        Timer { id: toastTimer; interval: 10000; onTriggered: toast.text = "" }
        function show(t, lvl) { if (t) { text = t; level = lvl === undefined ? 0 : lvl; toastTimer.interval = 10000; toastTimer.restart() } }
    }
    // Start the camera's stream only once the camera itself answers, and stop it when it goes
    // quiet. Without this QGroundControl retries RTSP about once a second against a camera that
    // is not there; GStreamer fails each time and the retries alone can stall the interface.
    Connections {
        target: _root._cam
        function onChanged() {
            if (!_root._cam || !_root._cam.autoVideo) {
                return
            }
            const video = QGroundControl.settingsManager.videoSettings
            if (!video) {
                return
            }
            const wanted = _root._cam.streamUrl
            if (_root._cam.online) {
                if (!_root._videoOn) {
                    _root._videoOn = true
                    if (_root._cam.ownRtsp && _root._rtsp) {
                        // Hold the RTSP conversation ourselves and let the pipeline take the
                        // plain UDP stream that comes out of it. The newer GStreamer's own
                        // rtspsrc is what this camera refuses.
                        _root._rtsp.start(wanted)
                        toast.show(qsTr("Камера озвалася — домовляюся про відео"))
                    } else {
                        video.rtspUrl.rawValue = wanted
                        video.videoSource.rawValue = video.rtspVideoSource
                        toast.show(qsTr("Камера озвалася — вмикаю відео"))
                    }
                }
            } else if (_root._videoOn) {
                _root._videoOn = false
                if (_root._rtsp) {
                    _root._rtsp.stop()
                }
                video.videoSource.rawValue = video.disabledVideoSource
                toast.show(qsTr("Камера мовчить — відео вимкнено, щоб не навантажувати застосунок"), 1)
            }
        }
    }

    // Keep trying rather than relying on one signal: if the camera is up, our client is meant
    // to be used, and it is sitting idle or has failed, start it again. A single missed
    // onChanged used to mean no video at all and no sign of why (29.12.2026).
    Timer {
        interval: 2000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            // Video does not depend on gimbal telemetry: they are separate subsystems, and the
            // camera streams over RTSP whether or not its angle feedback is flowing (proved on
            // hardware, 29-30.12.2026). So this no longer waits for the camera to be 'online';
            // it just keeps the stream going whenever the own-RTSP client is chosen.
            if (!_root._cam || !_root._rtsp || !_root._cam.ownRtsp) {
                return
            }
            // 0 Idle, 4 Failed - anything else is on its way or already playing
            const s = _root._rtsp.state
            if ((s === 0) || (s === 4)) {
                _root._rtsp.start(_root._cam.streamUrl)
            }
        }
    }

    // Our own RTSP client has got the camera sending: point the pipeline at the port it sends
    // to. From here on it is an ordinary UDP video stream, which any GStreamer decodes.
    Connections {
        target: _root._rtsp
        function onPlaying(rtpPort, caps) {
            const video = QGroundControl.settingsManager.videoSettings
            if (!video) {
                return
            }
            video.udpPort.rawValue = rtpPort
            video.videoSource.rawValue = caps.indexOf("H265") >= 0 ? video.udp265VideoSource
                                                                   : video.udp264VideoSource
            toast.show(qsTr("Відео пішло на порт %1").arg(rtpPort))
        }
        function onFailed(reason) {
            toast.show(qsTr("Відео: %1").arg(reason), 1)
        }
        function onNoPackets(rtpPort) {
            // The camera said yes and sent nothing: on Windows that is an inbound block on
            // this port. Say which port, so the fix is one command away.
            toast.show(qsTr("Камера погодилась, але відео на порт %1 не йде. Дозвольте вхідний UDP %1 у брандмауері.").arg(rtpPort), 1)
        }
    }

    Connections { target: _root._nav;    function onLastMessageChanged() { toast.show(_root._nav.lastMessage) } }
    Connections { target: _root._cam;      function onLastMessageChanged() { toast.show(_root._cam.lastMessage) } }

    StabKSettingsDialog {
        id:             settings
        anchors.fill:   parent
        visible:        false
        stabK:          _root._stabK
        nav:            _root._nav
        eff:            _root._eff
        vehicle:        _root._vehicle
        ui:             _root._ui
        onClosed:       visible = false
        onOpenBatteries: { visible = false; batteryDialog.visible = true }
        onOpenCompassCal: { visible = false; compassCal.visible = true }
    }

    CompassCalCard {
        id:             compassCal
        anchors.fill:   parent
        visible:        false
        cal:            QGroundControl.corePlugin.compassCal
        health:         _root._health
        vehicle:        _root._vehicle
        onClosed:       visible = false
    }

    BatteryDialog {
        id:             batteryDialog
        anchors.fill:   parent
        visible:        false
        book:           QGroundControl.corePlugin.batteries
        sync:           QGroundControl.corePlugin.batterySync
        onClosed:       visible = false
    }

    PreflightPanel {
        id:             preflight
        anchors.fill:   parent
        visible:        false
        health:         _root._health
        compassCal:     QGroundControl.corePlugin.compassCal
        onClosed:       visible = false
    }

    DiagPanel {
        id:             diag
        anchors.fill:   parent
        visible:        false
        vehicle:        _root._vehicle
        power:          _root._power
        health:         _root._health
        stabK:          _root._stabK
        ui:             _root._ui
        onClosed:       visible = false
    }
}
