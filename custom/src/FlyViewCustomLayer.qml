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
        rightEdgeTopInset:      _root.width - stabKPanel.defX
        rightEdgeCenterInset:   _root.width - tiltScale.defX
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

    StabKPanel {
        id:                 stabKPanel
        visible:            _root.shown("stabk")
        width:              340
        scale:              _root.s * 1.2
        transformOrigin:    Item.TopLeft
        readonly property real defX: _root.width - width * scale - 18 * _root.s
        readonly property real defY: 76 * _root.s
        function place() {
            x = Qt.binding(function() { return _root.placeX("stabk", stabKPanel, defX) })
            y = Qt.binding(function() { return _root.placeY("stabk", stabKPanel, defY) })
        }
        Component.onCompleted: place()
        dragArea.ui:        _root._ui
        dragArea.key:       "stabk"
        collapsed:          _root._ui ? _root._ui.stabKCollapsed : false
        onToggleCollapsed:  _root._ui.stabKCollapsed = !_root._ui.stabKCollapsed
        stabK:              _root._stabK
        vehicleConnected:   !!_root._vehicle
        armed:              _root._vehicle ? _root._vehicle.armed : false
        onOpenSettings:     settings.visible = true
        onPickTakeoff:      mapPick.mode = "takeoff"
        onPickDrone:        mapPick.mode = "drone"
        onOpenMarks:        marksDialog.visible = true
    }

    // With the Stab-K panel switched off, its settings stay reachable through this small button
    Rectangle {
        visible:        !_root.shown("stabk")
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

    // FR-18: O3 tilt from the FC mount (servo gimbal): the angle the pilot set, to the horizon when the
    // mount holds it (СТАБ) or to the frame (ФІКС). Without mount data: servo output or the fixed angle (~)
    Item {
        id:     tiltScale
        visible: _root.shown("tilt")
        opacity: _root.dimFor("gimbal")
        width:  170 * _root.s
        height: 320 * _root.s
        // default: right edge, under the Stab-K panel while that is in its place, otherwise at a fixed height
        readonly property real defX: _root.width - width
        readonly property real defY: _root.docked("stabk") ? stabKPanel.y + stabKPanel.height * stabKPanel.scale + 16 * _root.s
                                                           : 200 * _root.s
        function place() {
            x = Qt.binding(function() { return _root.placeX("tilt", tiltScale, defX) })
            y = Qt.binding(function() { return _root.placeY("tilt", tiltScale, defY) })
        }
        Component.onCompleted: place()
        // While the finger is on the scale it shows the dragged angle; after that what the mount reports
        property bool dragging: false
        property real dragTilt: 0
        readonly property real tilt:    dragging ? dragTilt : (_root._nav ? _root._nav.cameraTiltSet : 0)
        readonly property bool known:   !!_root._nav && _root._nav.gimbalKnown
        readonly property int  mode:    _root._nav ? _root._nav.gimbalMode : 0
        function ty(a) { return (16 + (-a) / 90 * 230) * _root.s }
        function angleAt(py) { return Math.max(-90, Math.min(0, -((py / _root.s - 16) / 230 * 90))) }

        // Drag along the scale: camera pitch to the FC (DO_MOUNT_CONTROL). The knob on the remote takes
        // over again as soon as it is turned: the FC follows whichever acted last
        MouseArea {
            x: 0; y: 0; width: 160 * _root.s; height: tiltScale.ty(-90) + 16 * _root.s
            enabled: !!_root._nav && !!_root._vehicle
            preventStealing: true
            onPressed: (mouse) => { tiltScale.dragTilt = tiltScale.angleAt(mouse.y); tiltScale.dragging = true; _root._nav.setCameraTilt(tiltScale.dragTilt, false) }
            onPositionChanged: (mouse) => { if (pressed) { tiltScale.dragTilt = tiltScale.angleAt(mouse.y); _root._nav.setCameraTilt(tiltScale.dragTilt, false) } }
            onReleased: (mouse) => { tiltScale.dragTilt = tiltScale.angleAt(mouse.y); _root._nav.setCameraTilt(tiltScale.dragTilt, true); tiltScale.dragging = false }
            onCanceled: tiltScale.dragging = false
        }
        Rectangle { x: 112 * _root.s; y: tiltScale.ty(0); width: 3 * _root.s; height: 230 * _root.s; color: Theme.c("#ffffff") }
        Repeater {
            model: [0, -45, -90]
            Text {
                x: 130 * _root.s; y: tiltScale.ty(modelData) - height / 2
                text: modelData + "°"; color: Theme.c("#eeeeee"); font.pixelSize: 16 * _root.s
            }
        }
        Rectangle {
            x: 104 * _root.s; y: tiltScale.ty(tiltScale.tilt) - height / 2
            width: 20 * _root.s; height: width; radius: width / 2; color: Theme.c("#4cc3ff")
        }
        Rectangle {
            y: tiltScale.ty(tiltScale.tilt) - height / 2
            width: tiltLbl.implicitWidth + 24 * _root.s; height: 40 * _root.s; radius: 8 * _root.s
            color: Theme.c("#e6141619")
            Text {
                id: tiltLbl; anchors.centerIn: parent; color: Theme.c("#ffffff"); font.pixelSize: 24 * _root.s; font.bold: true
                text: (tiltScale.known ? "" : "~") + Math.round(tiltScale.tilt) + "°"
            }
        }
        // Grip: moves the scale (the scale itself sets the angle)
        Rectangle {
            x: 4 * _root.s; y: tiltScale.ty(-90) + 24 * _root.s
            width: 44 * _root.s; height: 44 * _root.s; radius: 8 * _root.s
            color: Theme.c("#cc141619"); border.color: Theme.c("#5b5f63")
            GripDots { anchors.centerIn: parent; dot: Math.max(3, 6 * _root.s) }
            DragMove { target: tiltScale; ui: _root._ui; key: "tilt" }
        }
        Text {
            visible: !!_root._nav && _root._nav.tiltFromGcs && !tiltScale.dragging
            x: 0; y: tiltScale.ty(tiltScale.tilt) + 22 * _root.s
            text: qsTr("з планшета"); color: Theme.c("#4cc3ff"); font.pixelSize: 13 * _root.s; font.bold: true
        }
        Rectangle {
            visible:    tiltScale.known && tiltScale.mode > 0
            x:          150 * _root.s - width
            y:          tiltScale.ty(-90) + 24 * _root.s
            width:      modeCol.implicitWidth + 20 * _root.s; height: modeCol.implicitHeight + 10 * _root.s; radius: 8 * _root.s
            color:      tiltScale.mode === 1 ? Theme.c("#e6141619") : Theme.c("#e60f3a55")
            Column {
                id: modeCol; anchors.centerIn: parent
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: Theme.c("#ffffff"); font.pixelSize: 18 * _root.s; font.bold: true
                    text: tiltScale.mode === 1 ? qsTr("ФІКС") : qsTr("СТАБ")
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: Theme.c("#c9ced3"); font.pixelSize: 13 * _root.s
                    text: tiltScale.mode === 1 ? qsTr("до рами") : qsTr("до горизонту")
                }
            }
        }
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
        ReturnBanner {
            anchors.horizontalCenter: parent.horizontalCenter
            s:     _root.s
            ret:   _root._ret
            stale: _root._health && _root._health.stale
        }
        StabKAlert {
            anchors.horizontalCenter: parent.horizontalCenter
            s:                        _root.s
            vehicle:                  _root._vehicle
            stabK:                    _root._stabK
            cruise:                   _root._cruise
        }
    }

    // Home and "what happens without the radio" (stabret.lua): under the top bar on the left
    ReturnStatus {
        x:     72 * _root.s
        y:     70 * _root.s
        s:     _root.s
        ret:   _root._ret
        stale: _root._health && _root._health.stale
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
    Connections { target: _root._stabK;  function onLastMessageChanged() { toast.show(_root._stabK.lastMessage) } }
    Connections { target: _root._nav;    function onLastMessageChanged() { toast.show(_root._nav.lastMessage) } }
    Connections { target: _root._cruise; function onMessage(text) { toast.show(text) } }
    Connections { target: _root._stabLand; function onMessage(text) { toast.show(text) } }
    Connections { target: _root._ret;      function onMessage(text, level) { toast.show(text, level) } }

    // Return button (QGC's own RTL): stabret.lua 1.1 flies at RET_ALT and hovers over home (Roman 28.12).
    // The confirmation says so; without the script it warns that the drone will land. With the
    // script, RTL needs an armed drone in the air, camera position and a home, else the reason.
    readonly property var _guided: globals.guidedControllerFlyView
    readonly property string _rtlBlock: {
        if (!_ret || !_ret.seen) return ""
        if (!_vehicle || !_vehicle.armed || !_vehicle.flying) return qsTr("дрон не в повітрі")
        if (_health && _health.ekfKnown && !_health.ekfHorizPos) return qsTr("немає позиції від камери")
        if (_ret.home < 1) return qsTr("дому ще немає (чекаю камеру)")
        return ""
    }
    function _rtlMessage() {
        if (_rtlBlock !== "") return ""
        if (_ret && _ret.seen && !isNaN(_ret.retAlt))
            return qsTr("Повернутися додому? Висота %1 м, над домом зависне").arg(Math.round(_ret.retAlt))
        return qsTr("Звичайне повернення: висота за налаштуванням політника, удома СЯДЕ")
    }
    Connections {
        target: _root._guided ? _root._guided.confirmDialog : null
        ignoreUnknownSignals: true
        function onMessageChanged() { _root._fixRtlConfirm() }
        function onVisibleChanged() { _root._fixRtlConfirm() }
    }
    function _fixRtlConfirm() {
        const d = _guided ? _guided.confirmDialog : null
        if (!d || !d.visible || d.action !== _guided.actionRTL) return
        if (_rtlBlock !== "") {
            d.visible = false
            toast.show(qsTr("Повернення неможливе: %1").arg(_rtlBlock), 1)
            return
        }
        const m = _rtlMessage()
        if (d.message !== m) d.message = m
        // The script steers plain RTL (altitude, hover over home); Smart RTL would bypass it
        if (_ret && _ret.seen && d.optionText !== "") {
            d.optionChecked = false
            d.optionText = ""
        }
    }

    MapPickOverlay {
        id:             mapPick
        anchors.fill:   parent
        s:              _root.s
        mapControl:     _root.mapControl
        onPicked: (mode, coord) => {
            if (!coord || !coord.isValid) return
            if (mode === "takeoff") {
                _root._nav.setTakeoffPoint(coord.latitude, coord.longitude)
            } else if (mode === "drone") {
                _root._stabK.setDronePosition(coord.latitude, coord.longitude)
            } else if (mode === "mark") {
                const i = QGroundControl.corePlugin.marks.add(coord.latitude, coord.longitude, "")
                marksDialog.visible = true
                if (i >= 0) toast.show(qsTr("Мітку %1 додано").arg(QGroundControl.corePlugin.marks.marks[i].name), 0)
            }
        }
    }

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
        onOpenMarks:    { visible = false; marksDialog.visible = true }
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

    MarksMapLayer {
        mapControl:     _root.mapControl
        book:           QGroundControl.corePlugin.marks
    }

    MarksDialog {
        id:             marksDialog
        anchors.fill:   parent
        visible:        false
        book:           QGroundControl.corePlugin.marks
        vehicle:        _root._vehicle
        onClosed:       visible = false
        onPickOnMap:    { visible = false; mapPick.mode = "mark" }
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
