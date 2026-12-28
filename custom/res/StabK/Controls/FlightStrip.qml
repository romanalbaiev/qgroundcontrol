import QtQuick

import QGroundControl

import "StabKStyle.js" as Style

// Board B/D: top status bar, battery forecast bar, heading tape with "ДІМ", reticle, bottom bar.
// Sizes are in board pixels (1920 wide) multiplied by s.
Item {
    id: root

    property real s: 1
    property var  vehicle
    property var  stabK
    property var  cruise
    property var  stabLand
    property var  nav
    property var  power
    property var  health
    property var  ui
    property bool videoMain: false
    signal cruiseEngage()
    signal cruiseDisengage()
    signal openPreflight()
    signal openDiag()
    signal openBatteries()

    readonly property var _book: QGroundControl.corePlugin.batteries

    // Telemetry older than the stale limit: values are dimmed, the warning bar says how old
    readonly property real _dataOpacity: health && health.stale ? 0.4 : 1.0
    // One reading overdue (its own message, ~3 periods): only that value is dimmed
    function dim(item) { return health && health.staleItems.indexOf(item) >= 0 ? 0.4 : 1.0 }

    readonly property color barColor:  Theme.b("#cc0d0f11")   // 20 % transparent
    readonly property color chipColor: Theme.b("#191c1f")
    readonly property color green:     Theme.c("#3fc173")
    readonly property color yellow:    "#f4c430"
    readonly property color red:       Theme.c("#e5484d")
    readonly property color blue:      Theme.c("#6cc4ff")

    readonly property var  _bat:      vehicle && vehicle.batteries.count > 0 ? vehicle.batteries.get(0) : null
    // Charge, cells and minutes come from PowerLink: ArduPilot's own percentage assumes a full pack at power-on
    readonly property real _volt:     power && !isNaN(power.voltage) ? power.voltage : (_bat ? _bat.voltage.rawValue : NaN)
    readonly property real _pct:      power ? power.percent : NaN
    readonly property bool _pctRough: power ? power.percentFromVoltage : true
    readonly property real _tRemain:  power && !isNaN(power.minutesLeft) ? power.minutesLeft * 60 : NaN
    readonly property int  _cells:    power ? power.cells : 0
    readonly property real _heading:  vehicle ? vehicle.heading.rawValue : 0
    readonly property real _homeHdg:  vehicle ? vehicle.headingToHome.rawValue : NaN
    readonly property real _homeDist: vehicle ? vehicle.distanceToHome.rawValue : NaN
    readonly property real _tHome:    vehicle ? vehicle.timeToHome.rawValue : NaN

    function fmtTime(sec) {
        if (isNaN(sec) || sec < 0) return "--:--"
        var m = Math.floor(sec / 60), ss = Math.floor(sec % 60)
        return (m < 10 ? "0" : "") + m + ":" + (ss < 10 ? "0" : "") + ss
    }
    function fmtDist(m) {
        if (isNaN(m)) return "—"
        return m >= 1000 ? (m / 1000).toFixed(1) + " км" : Math.round(m) + " м"
    }
    function norm(a) { a = a % 360; return a < 0 ? a + 360 : a }
    // Elements switched off in settings («Елементи екрана»)
    function shown(key) { return !root.ui || root.ui.hiddenItems.indexOf(key) < 0 }

    // ---------------- top bar ----------------
    Rectangle {
        id:     topBar
        visible: root.shown("topBar")
        width:  parent.width
        height: 60 * root.s
        color:  root.barColor

        Row {
            anchors.left:           parent.left
            anchors.leftMargin:     16 * root.s
            anchors.verticalCenter: parent.verticalCenter
            spacing:                10 * root.s

            Rectangle {                                                                                            // QGC menu: settings, vehicle setup, analyze
                width: 44 * root.s; height: width; radius: 8 * root.s
                color: menuArea.pressed ? Theme.b("#2b3035") : root.chipColor
                Column {
                    anchors.centerIn: parent; spacing: 5 * root.s
                    Repeater { model: 3; Rectangle { width: 22 * root.s; height: 3 * root.s; radius: height / 2; color: Theme.c("#f4f4f4") } }
                }
                MouseArea { id: menuArea; anchors.fill: parent; onClicked: mainWindow.showToolSelectDialog() }
            }
            OsdChip { s: root.s; textColor: root.blue                                                              // FR-12
                // Loiter only comes from stabk_relay.lua holding a sliding PosHold: name it so
                text: !root.vehicle ? "—" : (root.vehicle.flightMode === "Loiter" ? qsTr("PosHold (Loiter)") : root.vehicle.flightMode)
            }
            OsdChip { s: root.s;                                                                                   // FR-12
                text: root.vehicle && root.vehicle.armed ? "ARM" : "DISARM"
                dot:  root.vehicle && root.vehicle.armed ? root.green : Theme.c("#8b9096")
            }
            OsdChip { s: root.s;                                                                                   // FR-90..93
                id:      cruiseChip
                visible: root.cruise && root.cruise.scriptPresent
                text:    root.cruise && root.cruise.state === 1
                         ? qsTr("КРУЇЗ %1° · %2 м").arg(Math.round(root.cruise.pitch) || 0).arg(Math.round(root.cruise.altitude))
                         : (root.cruise && root.cruise.state === 2 ? qsTr("КРУЇЗ · вихід") : qsTr("КРУЇЗ"))
                dot:     root.cruise && root.cruise.state > 0 ? root.yellow : "transparent"
                color:   cruiseArea.pressed ? Theme.b("#2b3035") : root.chipColor
                // not armed / wrong mode: dimmed; a press says why instead of sending
                opacity: root.cruise && root.cruise.state === 0 && !root.cruise.canEngage ? 0.45 : 1
                Rectangle {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    height: 4 * root.s; radius: 2 * root.s; color: root.yellow
                    width: parent.width * cruiseHold.progress
                }
                QtObject { id: cruiseHold; property real progress: 0 }
                NumberAnimation {
                    id: cruiseAnim; target: cruiseHold; property: "progress"; from: 0; to: 1; duration: 800
                    onFinished: if (cruiseArea.pressed) { cruiseHold.progress = 0; root.cruiseEngage() }
                }
                MouseArea {
                    id: cruiseArea
                    anchors.fill: parent
                    // A press that starts while cruising stops it; the press that engages must not
                    // stop it on release (CRZ_ST 1 can arrive before the finger lifts)
                    property bool activeAtPress: false
                    onPressed: {
                        activeAtPress = root.cruise.state !== 0
                        if (activeAtPress) return
                        if (root.cruise.canEngage) cruiseAnim.restart()
                        else root.cruiseEngage()
                    }
                    onReleased: {
                        if (activeAtPress) root.cruiseDisengage()
                        cruiseAnim.stop(); cruiseHold.progress = 0
                    }
                }
            }
            OsdChip { s: root.s;                                                                                   // StabLand (Pi 0.13)
                id:      landChip
                readonly property var  sl:   root.stabLand
                readonly property bool ready: sl && sl.canStart
                visible: sl && root.vehicle && root.vehicle.armed
                // separate sign that the drone is low enough to land (Roman 27.12: 3 m and lower)
                text:    !sl ? "" : (sl.landing ? qsTr("ПОСАДКА · %1 м").arg(isNaN(sl.altitude) ? "—" : sl.altitude.toFixed(1))
                                    : (ready ? qsTr("ПОСАДКА · ≤%1 м").arg(Math.round(sl.maxAlt * 10) / 10)
                                       : (isNaN(sl.altitude) ? qsTr("ПОСАДКА") : qsTr("ПОСАДКА · %1 м").arg(sl.altitude.toFixed(1)))))
                dot:     !sl ? "transparent" : (sl.landing ? root.yellow : (sl.modeOk && sl.altitudeOk ? root.green : "transparent"))
                color:   landArea.pressed ? Theme.b("#2b3035") : root.chipColor
                opacity: sl && !sl.landing && !ready ? 0.45 : 1
                Rectangle {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    height: 4 * root.s; radius: 2 * root.s; color: root.green
                    width: parent.width * landHold.progress
                }
                QtObject { id: landHold; property real progress: 0 }
                NumberAnimation {
                    id: landAnim; target: landHold; property: "progress"; from: 0; to: 1; duration: 800
                    onFinished: if (landArea.pressed) { landHold.progress = 0; landChip.sl.start() }
                }
                MouseArea {
                    id: landArea
                    anchors.fill: parent
                    // landing: one press cancels; otherwise a hold starts it, or a press says why not
                    property bool activeAtPress: false
                    onPressed: {
                        activeAtPress = landChip.sl.landing || landChip.sl.commandPending
                        if (activeAtPress) return
                        if (landChip.ready) landAnim.restart()
                        else landChip.sl.start()
                    }
                    onReleased: {
                        if (activeAtPress) landChip.sl.cancel()
                        landAnim.stop(); landHold.progress = 0
                    }
                }
            }
        }

        Row {
            anchors.horizontalCenter:   parent.horizontalCenter
            anchors.verticalCenter:     parent.verticalCenter
            spacing:                    10 * root.s
            opacity:                    root._dataOpacity

            OsdChip { s: root.s;                                                                                   // FR-04
                opacity: root.dim("rc")
                property int rssi: root.power ? root.power.rssiPct : -1
                text: rssi >= 0 && rssi <= 100 ? qsTr("ELRS · %1%").arg(rssi) : qsTr("ELRS · —")
                dot:  rssi > 60 && rssi <= 100 ? root.green : (rssi > 30 && rssi <= 100 ? root.yellow : root.red)
            }
            OsdChip { s: root.s;                                                                                   // FR-19
                // position error from Stab-K · heading source (compass / gyro only) · EKF attitude
                readonly property bool posOk:   root.stabK && root.stabK.sendingPosition && !isNaN(root.stabK.hAcc)
                readonly property bool magOk:   root.health && root.health.magHealthy
                readonly property bool ekfBad:  root.health && root.health.ekfKnown && !root.health.ekfAttitude
                text: (posOk ? qsTr("НАВ ±%1 м").arg(root.stabK.hAcc.toFixed(1)) : qsTr("НАВ —"))
                      + " · " + (root.health ? root.health.headingSource : "—")
                dot:  ekfBad ? root.red : (posOk && magOk ? root.green : root.yellow)
            }
            OsdChip { s: root.s;                                                                                   // GPS on the Pi: hint only
                visible: root.stabK && root.stabK.gpsReported
                text: !root.stabK ? "GPS" : root.stabK.gpsState === 1 ? qsTr("GPS узгоджено")
                      : root.stabK.gpsState === 2 ? qsTr("GPS ПІДОЗРА") : root.stabK.gpsState === 3 ? qsTr("GPS не перевірено") : qsTr("GPS немає")
                dot:  !root.stabK ? "transparent" : root.stabK.gpsState === 1 ? root.green
                      : root.stabK.gpsState === 2 ? root.red : root.yellow
            }
            OsdChip { s: root.s;                                                                                   // FR-19.1 (was ОПІР)
                text: "STAB-K"
                dot:  !root.stabK || !root.stabK.connected ? root.red
                      : (root.stabK.state === 3 ? root.green : (root.stabK.state === 2 || root.stabK.state === 0 ? root.yellow : root.red))
            }
        }

        Row {
            anchors.right:          parent.right
            anchors.rightMargin:    16 * root.s
            anchors.verticalCenter: parent.verticalCenter
            spacing:                10 * root.s
            opacity:                root._dataOpacity

            OsdChip { s: root.s;                                                                                   // FR-03
                text: root.fmtTime(root.vehicle && root.nav ? root.nav.flightTime : NaN)
                dot:  root.vehicle && root.vehicle.armed ? root.red : "transparent"
            }
            OsdChip { s: root.s;                                                                                   // FR-01, FR-01.1
                opacity: root.dim("sys")
                // tap: choose the installed pack
                MouseArea { anchors.fill: parent; onClicked: root.openBatteries() }
                text: (root._book && root._book.activeName ? root._book.activeName + " · " : "")
                      + (isNaN(root._pct) ? "—" : (root._pctRough ? "~" : "") + Math.round(root._pct) + "%")
                      + " · " + (isNaN(root._volt) ? "—" : root._volt.toFixed(1) + " В")
                      + (root._cells > 0 ? " (" + (root._volt / root._cells).toFixed(2) + ")" : "")
                      + (isNaN(root._tRemain) || root._tRemain <= 0 ? "" : " · " + Math.round(root._tRemain / 60) + " хв")
                dot:  isNaN(root._pct) ? "transparent" : (root._pct > 30 ? root.green : (root._pct > 15 ? root.yellow : root.red))
            }
        }
    }

    // FR-22: battery forecast. Green = remaining, yellow mark = needed to return home, red mark = 20 %
    Rectangle {
        id:     batBar
        visible: root.shown("batBar")
        anchors.top: topBar.bottom
        width:  parent.width
        height: 8 * root.s
        color:  Theme.c("#3a3d40")
        Rectangle {
            height: parent.height
            width:  isNaN(root._pct) ? 0 : parent.width * Math.max(0, Math.min(1, root._pct / 100))
            color:  root._pct > 30 ? root.green : (root._pct > 15 ? root.yellow : root.red)
        }
        Rectangle { x: parent.width * 0.2; y: -4 * root.s; width: 4 * root.s; height: 16 * root.s; color: root.red }
        Rectangle {
            readonly property real need: (!isNaN(root._tHome) && root._tRemain > 0 && root._pct > 0)
                                         ? root._tHome * root._pct / root._tRemain : NaN
            visible: !isNaN(need)
            x: parent.width * Math.min(1, (20 + (isNaN(need) ? 0 : need)) / 100)
            y: -4 * root.s; width: 4 * root.s; height: 16 * root.s; color: root.yellow
        }
    }

    // ---------------- heading tape (FR-10) with home marker (FR-07) ----------------
    // Own size on top of the OSD scale (settings: «Розмір компаса»)
    readonly property real hs: s * (ui ? ui.headingScalePct / 100 : 1)
    Rectangle {   // backing: keeps the tape readable over bright sky
        visible: root.shown("compass")
        anchors.horizontalCenter: tape.horizontalCenter
        y: tape.y - 6 * root.hs
        width: tape.width + 40 * root.hs
        height: 104 * root.hs
        radius: 8 * root.hs
        color: Theme.compassBacking
        DragMove { target: tape; ui: root.ui; key: "heading" }   // the whole backing is the handle
    }
    Item {
        id:                         tape
        visible:                    root.shown("compass")
        opacity:                    root.dim("attitude")
        width:                      920 * root.hs
        height:                     50 * root.hs
        clip:                       true
        // Draggable like the other panels; default: centred under the battery bar
        readonly property real defX: (root.width - width) / 2
        readonly property real defY: batBar.y + batBar.height + 12 * root.hs
        function place() {
            x = Qt.binding(function() {
                const rev = root.ui ? root.ui.layoutRevision : 0
                const f = root.ui ? root.ui.posX("heading") : -1
                return f >= 0 ? f * (root.width - width) : defX
            })
            y = Qt.binding(function() {
                const rev = root.ui ? root.ui.layoutRevision : 0
                const f = root.ui ? root.ui.posY("heading") : -1
                return f >= 0 ? f * (root.height - height) : defY
            })
        }
        Component.onCompleted: place()
        DragMove { ui: root.ui; key: "heading" }
        readonly property real span: 120
        readonly property real pxPerDeg: width / span

        Repeater {
            model: 49
            Item {
                readonly property real deg: Math.round(root._heading / 5) * 5 + (index - 24) * 5
                readonly property real xx:  tape.width / 2 + (deg - root._heading) * tape.pxPerDeg
                x: xx; y: 0
                Rectangle {
                    width: 2 * root.hs
                    height: (parent.deg % 15 === 0) ? 18 * root.hs : 10 * root.hs
                    color: Theme.c("#ffffff")
                }
                Text {
                    visible: parent.deg % 15 === 0
                    y: 20 * root.hs
                    anchors.horizontalCenter: parent.left
                    color: Theme.c("#ffffff")
                    font.pixelSize: 19 * root.hs
                    text: {
                        var d = root.norm(parent.deg)
                        return d === 0 ? "N" : d === 90 ? "E" : d === 180 ? "S" : d === 270 ? "W" : d.toFixed(0)
                    }
                }
            }
        }
    }
    Rectangle {
        visible:                    root.shown("compass")
        anchors.horizontalCenter:   tape.horizontalCenter
        anchors.top:                tape.top
        anchors.topMargin:          22 * root.hs
        width:  96 * root.hs; height: 40 * root.hs; radius: 8 * root.hs
        color:  Theme.c("#e6141619")
        Text {
            anchors.centerIn: parent
            color: Theme.c("#ffffff"); font.pixelSize: 27 * root.hs; font.bold: true
            text: Math.round(root.norm(root._heading)) + "°"
        }
    }
    Text {                                                                                           // FR-07
        visible:                    !isNaN(root._homeHdg) && root.shown("compass")
        anchors.left:               tape.left
        anchors.leftMargin:         26 * root.hs
        anchors.top:                tape.bottom
        anchors.topMargin:          4 * root.hs
        color:                      root.yellow
        font.pixelSize:             20 * root.hs
        font.bold:                  true
        readonly property real rel: ((root._homeHdg - root._heading + 540) % 360) - 180
        text: (rel < -3 ? "◀ " : "") + qsTr("ДІМ %1°").arg(Math.round(root.norm(root._homeHdg))) + (rel > 3 ? " ▶" : "")
    }

    // ---------------- reticle «Хрест» (FR-26) ----------------
    // modes from settings: 0 «Хрест», 1 «Великий хрест», 2 «Вимкнено»
    Item {
        readonly property int  mode:  root.ui ? root.ui.reticleMode : 0
        readonly property real k:     mode === 1 ? 2.5 : 1.0
        readonly property color col:  Style.reticleColors[root.ui ? root.ui.reticleColor : 0] || "#ffffff"
        visible:            root.videoMain && mode !== 2
        anchors.centerIn:   parent
        width: 84 * root.s * k; height: width
        readonly property real arm: 32 * root.s * k
        readonly property real gap: width - 2 * arm
        Rectangle { x: 0;                           y: parent.height / 2 - 1.5 * root.s; width: parent.arm; height: 3 * root.s; color: parent.col }
        Rectangle { x: parent.arm + parent.gap;     y: parent.height / 2 - 1.5 * root.s; width: parent.arm; height: 3 * root.s; color: parent.col }
        Rectangle { y: 0;                           x: parent.width / 2 - 1.5 * root.s;  height: parent.arm; width: 3 * root.s; color: parent.col }
        Rectangle { y: parent.arm + parent.gap;     x: parent.width / 2 - 1.5 * root.s;  height: parent.arm; width: 3 * root.s; color: parent.col }
    }

    // ---------------- bottom bar (FR-05, 06, 07, 03) ----------------
    Rectangle {
        id:             bottomBar
        visible:        root.shown("bottomBar")
        anchors.bottom: parent.bottom
        width:          parent.width
        height:         60 * root.s
        color:          root.barColor

        Row {
            anchors.left:           parent.left
            anchors.leftMargin:     20 * root.s
            anchors.verticalCenter: parent.verticalCenter
            spacing:                36 * root.s
            opacity:                root._dataOpacity

            OsdValue { s: root.s;
                opacity: root.dim("position")
                readonly property real vs: root.vehicle ? root.vehicle.climbRate.rawValue : 0
                label: qsTr("ВИС"); value: root.vehicle ? root.vehicle.altitudeRelative.rawValue.toFixed(1) : "—"
                unit:  qsTr("м ") + (vs >= 0 ? "▲" : "▼") + Math.abs(vs).toFixed(1)
            }
            OsdValue { s: root.s; opacity: root.dim("hud"); label: qsTr("ШВ"); value: root.vehicle ? root.vehicle.groundSpeed.rawValue.toFixed(1) : "—"; unit: qsTr("м/с") }
            OsdValue { s: root.s;
                label: qsTr("ДОДОМУ")
                value: isNaN(root._homeDist) ? "—" : (root._homeDist >= 1000 ? "~" + (root._homeDist / 1000).toFixed(1) : "~" + Math.round(root._homeDist))
                unit:  (isNaN(root._homeDist) ? "" : (root._homeDist >= 1000 ? qsTr("км") : qsTr("м")))
                       + (root.stabK && !isNaN(root.stabK.hAcc) ? " ±" + root.stabK.hAcc.toFixed(1) + qsTr(" м") : "")
            }
            OsdValue { s: root.s;                                       // battery current and used capacity
                readonly property real amps: root.power ? root.power.current : NaN
                visible: root.shown("current")
                opacity: root.dim("sys")
                label: qsTr("СТРУМ"); value: isNaN(amps) ? "—" : amps.toFixed(1); unit: qsTr("А")
            }
            OsdValue { s: root.s;
                readonly property real used: root.power ? root.power.consumedMah : NaN
                visible: root.shown("current")
                opacity: root.dim("sys")
                label: qsTr("СПОЖИТО"); value: isNaN(used) ? "—" : Math.round(used); unit: qsTr("мА·год")
            }
            OsdValue { s: root.s; label: qsTr("ЧАС"); value: Qt.formatTime(clock.now, "hh:mm"); unit: "" }
        }
        Row {
            anchors.right:          parent.right
            anchors.rightMargin:    12 * root.s
            anchors.verticalCenter: parent.verticalCenter
            spacing:                10 * root.s
            // Pack voltage and per cell (Roman 28.12, in place of the hold hint). Yellow below the pack's
            // warning level per cell, red below its critical level (the same fields that go to the FC).
            OsdValue {
                id: packVolt
                s: root.s
                anchors.verticalCenter: parent.verticalCenter
                opacity: root.dim("sys")
                readonly property var  book: QGroundControl.corePlugin.batteries
                readonly property var  pack: book && book.activeIndex >= 0 && book.activeIndex < book.batteries.length ? book.batteries[book.activeIndex] : null
                readonly property real cell: root._cells > 0 && !isNaN(root._volt) ? root._volt / root._cells : NaN
                label: qsTr("АКБ")
                value: isNaN(root._volt) ? "—" : root._volt.toFixed(1)
                unit:  qsTr("В") + (isNaN(cell) ? "" : " · " + cell.toFixed(2) + qsTr(" В/банку"))
                valueColor: isNaN(cell) || !pack ? Theme.c("#ffffff")
                          : (cell < pack.vCrit ? root.red : (cell < pack.vWarn ? root.yellow : Theme.c("#ffffff")))
            }
            OsdChip {
                s: root.s * 0.85; text: qsTr("ПЕРЕВІРКА")
                dot: root.health && root.health.checks.some(c => c.state === 0) ? root.red : "transparent"
                MouseArea { anchors.fill: parent; onClicked: root.openPreflight() }
            }
            OsdChip {
                s: root.s * 0.85; text: qsTr("ДІАГН.")
                MouseArea { anchors.fill: parent; onClicked: root.openDiag() }
            }
        }
    }
    QtObject { id: clock; property date now: new Date() }
    Timer { interval: 1000; running: true; repeat: true; onTriggered: clock.now = new Date() }
}
