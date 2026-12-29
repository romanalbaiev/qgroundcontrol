import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

import "StabKStyle.js" as Style

// Settings: Stab-K (Pi parameters), video overlay camera, efficiency model, cruise (FC script parameters)
Rectangle {
    id: root
    property var stabK
    property var nav
    property var eff
    property var vehicle
    property var ui
    property var usbVideo: QGroundControl.corePlugin.usbVideo
    readonly property var _ret: QGroundControl.corePlugin.stabReturn
    // Settings are split into groups by kind; one group is shown at a time
    property int tab: 0
    readonly property var _tabs: [qsTr("Батарея, фейлсейв"), qsTr("Відеолінк, камера"), qsTr("Стабілізація, ефективність"), qsTr("Інтерфейс"), qsTr("Камера й підвіс"), qsTr("Лінк, стабілізація")]
    readonly property var _cam: QGroundControl.corePlugin.camera
    readonly property var _video: QGroundControl.settingsManager.videoSettings

    // A parameter of stabret.lua / stabland.lua: the value lives on the drone. Shown as read, edited
    // here and written only with the button (disarmed, one PARAM_SET, confirmed).
    component RetParamRow: ColumnLayout {
        id: rp
        property string name
        property string label
        property string hint
        property real   fcValue: NaN
        property bool   missing: false
        property real   min: 0
        property real   max: 100
        property real   step: 1
        property int    decimals: 0
        property real   edit: NaN
        readonly property bool known: !isNaN(fcValue)
        onFcValueChanged: if (known) edit = fcValue
        Component.onCompleted: if (known) edit = fcValue
        onVisibleChanged: if (visible && known) edit = fcValue     // reopened: start from the drone's value
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            NumRow {
                Layout.fillWidth: true
                enabled: rp.known
                opacity: rp.known ? 1 : 0.45
                label: rp.label
                value: isNaN(rp.edit) ? rp.min : rp.edit
                step: rp.step; decimals: rp.decimals; min: rp.min; max: rp.max; units: qsTr("м")
                onChanged: (v) => rp.edit = v
            }
            Rectangle {
                readonly property bool can: rp.known && root._ret && root._ret.canWrite && Math.abs(rp.edit - rp.fcValue) > 0.01
                Layout.preferredWidth: 130; Layout.preferredHeight: 40; radius: 6
                opacity: can ? 1 : 0.4
                color: wArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                Text { anchors.centerIn: parent; text: qsTr("Записати"); color: Theme.d("#ffffff"); font.pixelSize: 14; font.bold: true }
                MouseArea { id: wArea; anchors.fill: parent; enabled: parent.can; onClicked: root._ret.write(rp.name, rp.edit) }
            }
        }
        Text {
            Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 13
            readonly property bool mine: root._ret && root._ret.writeName === rp.name && root._ret.writeState > 0
            color: mine && root._ret.writeState === 2 ? Theme.d("#ff6b6b") : (mine && root._ret.writeState === 3 ? Theme.d("#7ee081")
                 : (!rp.known ? Theme.d("#EF9F27") : Theme.d("#b8bcc2")))
            text: mine ? root._ret.writeText
                 : (!rp.known ? (rp.missing ? qsTr("%1 не прочитано: скрипта на дроні немає або зв'язок слабкий").arg(rp.name)
                                            : qsTr("%1: читаю з дрона…").arg(rp.name))
                              : (root._ret && root._ret.armed ? qsTr("Дрон заармлено: записати можна лише на землі. ") + rp.hint : rp.hint))
        }
    }
    signal closed()
    signal openBatteries()
    signal openCompassCal()

    color: Theme.d("#99000000")

    property string _backupMessage: ""
    property bool   _backupOk: false

    // Android's picker filters by MIME type and knows none for .ini (the file showed greyed out), and a
    // FileDialog closed from the system picker would not open again: so no filter on Android and a new
    // dialog for every press, destroyed once it is answered.
    readonly property var _iniFilters: Qt.platform.os === "android" ? [] : [qsTr("Налаштування (*.ini)"), qsTr("Усі файли (*)")]

    Component {
        id: saveDialogComponent
        FileDialog {
            title:          qsTr("Зберегти налаштування")
            fileMode:       FileDialog.SaveFile
            nameFilters:    root._iniFilters
            defaultSuffix:  "ini"
            onAccepted: {
                const err = root.ui.exportSettings(selectedFile)
                root._backupOk = err === ""
                root._backupMessage = err === "" ? qsTr("Збережено: %1").arg(decodeURIComponent(selectedFile.toString().split("/").pop()))
                                                 : qsTr("Не збережено: %1").arg(err)
                destroy()
            }
            onRejected: destroy()
        }
    }
    Component {
        id: openDialogComponent
        FileDialog {
            title:          qsTr("Завантажити налаштування")
            fileMode:       FileDialog.OpenFile
            nameFilters:    root._iniFilters
            onAccepted: {
                const err = root.ui.importSettings(selectedFile)
                root._backupOk = err === ""
                if (err === "") {
                    root._backupMessage = qsTr("Завантажено. Застосунок закриється за 3 с — відкрийте його знову.")
                                          + (root.ui.importNote() !== "" ? " " + root.ui.importNote() : "")
                    quitTimer.start()
                } else {
                    root._backupMessage = qsTr("Не завантажено: %1").arg(err)
                }
                destroy()
            }
            onRejected: destroy()
        }
    }
    Timer { id: quitTimer; interval: 3000; onTriggered: root.ui.quitApp() }
    Connections {
        target: root.ui
        function onImportFinished(error) {
            root._backupOk = error === ""
            if (error === "") {
                root._backupMessage = qsTr("Завантажено. Застосунок закриється за 3 с — відкрийте його знову.")
                                      + (root.ui.importNote() !== "" ? " " + root.ui.importNote() : "")
                quitTimer.start()
            } else {
                root._backupMessage = qsTr("Не завантажено: %1").arg(error)
            }
        }
    }

    // FactPanelController takes the active vehicle when it is created, so create it only once a vehicle exists
    Loader {
        id:                 fcLoader
        active:             !!root.vehicle
        sourceComponent:    Component { Item { property var controller: FactPanelController { } } }
    }

    // Depends on parametersReady so the bindings re-evaluate once the FC parameters are loaded
    function fcFact(name) {
        return root.vehicle && fcLoader.item && root.vehicle.parameterManager.parametersReady
               ? fcLoader.item.controller.getParameterFact(-1, name, false) : null
    }

    // Own colours: starting from the current preset keeps its other colour
    function _ownColour(bgColour, fgColour) {
        if (!root.ui) { return }
        if (root.ui.theme !== Theme.ownIndex && Theme.bg) {
            root.ui.themeBg = Theme.bg
            root.ui.themeFg = Theme.fg
        }
        if (bgColour) { root.ui.themeBg = bgColour }
        if (fgColour) { root.ui.themeFg = fgColour }
        root.ui.theme = Theme.ownIndex
    }

    component Section: Text { color: Theme.d("#6cc4ff"); font.pixelSize: 18; font.bold: true; Layout.topMargin: 12 }

    MouseArea { anchors.fill: parent; onClicked: root.closed() }

    Rectangle {
        anchors.centerIn: parent
        width:  Math.min(parent.width - 40, 760)
        height: parent.height - 60
        radius: 10
        color:  Theme.d("#f00d0f11")
        border.color: Theme.d("#5b5f63")
        MouseArea { anchors.fill: parent }   // swallow clicks

        Text { x: 20; y: 16; text: qsTr("Налаштування"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            x: parent.width - 60; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }

        RowLayout {
            id: tabBar
            x: 20; y: 64
            width: parent.width - 40
            spacing: 6
            Repeater {
                model: root._tabs
                Rectangle {
                    readonly property bool sel: root.tab === index
                    Layout.fillWidth: true; Layout.preferredHeight: 44; radius: 6
                    color: sel ? Theme.d("#2563eb") : Theme.d("#24282c")
                    border.color: sel ? Theme.d("#6cc4ff") : Theme.d("#5b5f63")
                    Text {
                        anchors.fill: parent; anchors.margins: 4
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                        text: modelData; color: Theme.d("#ffffff"); font.pixelSize: 14; font.bold: parent.sel
                    }
                    MouseArea { anchors.fill: parent; onClicked: { root.tab = index; flick.contentY = 0 } }
                }
            }
        }

        Flickable {
            id: flick
            x: 20; y: tabBar.y + tabBar.height + 8
            width: parent.width - 40; height: parent.height - y - 16
            contentHeight: col.implicitHeight
            clip: true

            ColumnLayout {
                id: col
                width: parent.width
                spacing: 6

                ColumnLayout {
                    visible: root.tab === 0
                    Layout.fillWidth: true
                    spacing: 6

                    Section { text: qsTr("Батареї") }
                    Rectangle {
                        Layout.preferredWidth: 300; Layout.preferredHeight: 40; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        Text {
                            anchors.centerIn: parent; color: Theme.d("#ffffff"); font.pixelSize: 14
                            text: QGroundControl.corePlugin.batteries && QGroundControl.corePlugin.batteries.activeName
                                  ? qsTr("Батареї · встановлено: %1").arg(QGroundControl.corePlugin.batteries.activeName)
                                  : qsTr("Батареї · не обрано")
                        }
                        MouseArea { anchors.fill: parent; onClicked: root.openBatteries() }
                    }

                    Section { text: qsTr("Повернення") }
                    RetParamRow {
                        name: "RET_ALT"
                        label: qsTr("Висота повернення (RET_ALT)")
                        hint: qsTr("Метри над точкою зльоту. Має бути вище за найвищу перешкоду дорогою. Якщо дрон уже вище, він лишається на своїй висоті. Кнопка Return: ця висота і зависання над домом.")
                        fcValue: root._ret ? root._ret.retAlt : NaN
                        missing: root._ret ? root._ret.scriptMissing : false
                        min: 30; max: 110; step: 5
                    }
                    RetParamRow {
                        name: "SLND_ALT_MAX"
                        label: qsTr("Найбільша висота для посадки (SLND_ALT_MAX)")
                        hint: qsTr("Нижче — посадка (чип «ПОСАДКА», кнопка D). Вище — D утримати 2 с: повернення додому.")
                        fcValue: root._ret ? root._ret.slndAltMax : NaN
                        missing: root._ret ? root._ret.slndMissing : false
                        min: 2; max: 10; step: 0.5; decimals: 1
                    }
                }
                ColumnLayout {
                    visible: root.tab === 1
                    Layout.fillWidth: true
                    spacing: 6

                    Section {
                        text: qsTr("Відео з USB-карти захоплення")
                        visible: !!root.usbVideo && root.usbVideo.supported
                    }
                    NumRow {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        label: qsTr("Брати відео з USB-карти"); isSwitch: true
                        value: root.usbVideo && root.usbVideo.enabled ? 1 : 0
                        onChanged: (v) => root.usbVideo.enabled = v >= 0.5
                    }
                    Text {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: !root.usbVideo ? "" : qsTr("Стан: %1%2%3. У Video Source застосунку лишайте «Video Stream Disabled».")
                              .arg(root.usbVideo.status)
                              .arg(root.usbVideo.device ? " · " + root.usbVideo.device : "")
                              .arg(root.usbVideo.format ? " · " + root.usbVideo.format : "")
                    }
                    RowLayout {                                  // desktop: which camera of the system is the card
                        visible: !!root.usbVideo && root.usbVideo.supported && root.usbVideo.cameras.length > 0
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: qsTr("Пристрій"); color: Theme.d("#e8e8e8"); font.pixelSize: 15 }
                        QGCComboBox {
                            Layout.fillWidth: true
                            model: root.usbVideo ? root.usbVideo.cameras : []
                            currentIndex: root.usbVideo ? root.usbVideo.cameraIndex : 0
                            onActivated: (index) => root.usbVideo.cameraIndex = index
                        }
                    }
                    RowLayout {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: qsTr("Режим карти"); color: Theme.d("#e8e8e8"); font.pixelSize: 15 }
                        QGCComboBox {
                            Layout.fillWidth: true
                            model: root.usbVideo ? root.usbVideo.modes : []
                            currentIndex: root.usbVideo ? root.usbVideo.modeIndex : 0
                            onActivated: (index) => root.usbVideo.modeIndex = index
                        }
                    }
                    Text {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Список — те, що віддає сама карта (з'являється, коли вона підключена). «Автоматично» бере найбільший розмір із плавною частотою (від 25 к/с) — 1080p, якщо карта його дає; без стиснення (YUYV) має перевагу над MJPEG. Чіткішим за вихід окулярів відео не стане.") + (root.usbVideo && root.usbVideo.cameras.length > 0 ? qsTr(" На ноутбуці карту не можна одночасно відкрити тут і у Video Source QGC або іншій програмі (OBS, Камера).") : "")
                    }
                    ChoiceRow {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        label: qsTr("Кадр на екрані")
                        choices: [qsTr("Вписати"), qsTr("Заповнити (обрізати)"), qsTr("Розтягнути")]
                        current: root.usbVideo ? root.usbVideo.fillMode : 0
                        onPicked: (i) => root.usbVideo.fillMode = i
                    }
                    NumRow { visible: !!root.usbVideo && root.usbVideo.supported; label: qsTr("Яскравість"); value: root.usbVideo ? root.usbVideo.brightness : 0; step: 5; min: -50; max: 50; units: "%"; onChanged: (v) => root.usbVideo.brightness = v }
                    NumRow { visible: !!root.usbVideo && root.usbVideo.supported; label: qsTr("Контраст"); value: root.usbVideo ? root.usbVideo.contrast : 100; step: 5; min: 50; max: 200; units: "%"; onChanged: (v) => root.usbVideo.contrast = v }
                    NumRow { visible: !!root.usbVideo && root.usbVideo.supported; label: qsTr("Насиченість"); value: root.usbVideo ? root.usbVideo.saturation : 100; step: 10; min: 0; max: 200; units: "%"; onChanged: (v) => root.usbVideo.saturation = v }
                    NumRow { visible: !!root.usbVideo && root.usbVideo.supported; label: qsTr("Гама (більше — світліші тіні)"); value: root.usbVideo ? root.usbVideo.gamma : 100; step: 5; min: 50; max: 200; units: "%"; onChanged: (v) => root.usbVideo.gamma = v }
                    NumRow { visible: !!root.usbVideo && root.usbVideo.supported; label: qsTr("Різкість"); value: root.usbVideo ? root.usbVideo.sharpness : 0; step: 10; min: 0; max: 200; units: "%"; onChanged: (v) => root.usbVideo.sharpness = v }
                    Rectangle {
                        visible: !!root.usbVideo && root.usbVideo.supported
                        Layout.preferredWidth: 300; Layout.preferredHeight: 36; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        Text { anchors.centerIn: parent; text: qsTr("Скинути обробку відео"); color: Theme.d("#ffffff"); font.pixelSize: 14 }
                        MouseArea { anchors.fill: parent; onClicked: root.usbVideo.resetProcessing() }
                    }

                    Section { text: qsTr("Камера O3 для міток на відео") }
                    NumRow { label: qsTr("Горизонтальний кут огляду"); value: root.nav.hfov; step: 1; min: 30; max: 170; units: "°"; onChanged: (v) => root.nav.hfov = v }
                    NumRow { label: qsTr("Канал серви нахилу (0 — фіксований кут)"); value: root.nav.tiltChannel; step: 1; min: 0; max: 16; onChanged: (v) => root.nav.tiltChannel = v }
                    NumRow { label: qsTr("PWM серви: камера в горизонт"); value: root.nav.tiltPwmLevel; step: 10; min: 800; max: 2200; visible: root.nav.tiltChannel > 0; onChanged: (v) => root.nav.tiltPwmLevel = v }
                    NumRow { label: qsTr("PWM серви: камера вниз −90°"); value: root.nav.tiltPwmDown; step: 10; min: 800; max: 2200; visible: root.nav.tiltChannel > 0; onChanged: (v) => root.nav.tiltPwmDown = v }
                    NumRow { label: qsTr("Фіксований нахил камери"); value: root.nav.fixedTilt; step: 1; min: -90; max: 30; units: "°"; visible: root.nav.tiltChannel === 0; onChanged: (v) => root.nav.fixedTilt = v }
                    NumRow { label: qsTr("Висота точки зльоту над рівнем моря"); value: root.nav.originAltAmsl; step: 5; min: -100; max: 3000; units: qsTr("м"); onChanged: (v) => root.nav.originAltAmsl = v }
                }
                ColumnLayout {
                    visible: root.tab === 2
                    Layout.fillWidth: true
                    spacing: 6

                    Section { text: qsTr("Stab-K (параметри на Pi)") }
                    // Pi 0.13: the position goes out by itself (SK_AUTO=1); switching it off is only for checks
                    CheckRow {
                        visible: root.stabK && root.stabK.connected
                        label: qsTr("Позиція від камери в EKF (вимикати лише для перевірок)")
                        checked: root.stabK ? root.stabK.positionEnabled : false
                        onToggled: (on) => on ? root.stabK.enable() : root.stabK.disable()
                    }
                    Text {
                        visible: root.stabK && root.stabK.connected && !root.stabK.positionEnabled
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#EF9F27"); font.pixelSize: 13
                        text: qsTr("Вимкнено: PosHold не працює, політник перейде в AltHold, доки позицію знову не ввімкнено. Вийти з утримання в польоті можна й перемикачем режимів на пульті.")
                    }
                    Text {
                        visible: !root.stabK || !root.stabK.settingsLoaded
                        color: Theme.d("#c9ced3"); font.pixelSize: 14
                        text: root.stabK && root.stabK.connected ? qsTr("Завантаження…") : qsTr("Немає зв'язку зі Stab-K")
                    }
                    Repeater {
                        model: root.stabK ? root.stabK.settings : []
                        NumRow {
                            label: modelData.label; value: modelData.value; step: modelData.step
                            min: modelData.min; max: modelData.max; decimals: modelData.decimals
                            units: modelData.units; isSwitch: modelData.isSwitch; pending: modelData.pending
                            onChanged: (v) => root.stabK.setSetting(modelData.name, v)
                        }
                    }
                    Rectangle {
                        Layout.preferredWidth: 220; Layout.preferredHeight: 36; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        visible: root.stabK && root.stabK.connected
                        Text { anchors.centerIn: parent; text: qsTr("Перечитати з Pi"); color: Theme.d("#ffffff"); font.pixelSize: 14 }
                        MouseArea { anchors.fill: parent; onClicked: root.stabK.requestSettings() }
                    }

                    Section { text: qsTr("Компас") }
                    Rectangle {
                        Layout.preferredWidth: 300; Layout.preferredHeight: 40; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        Text { anchors.centerIn: parent; color: Theme.d("#ffffff"); font.pixelSize: 14; text: qsTr("Калібрувати компас…") }
                        MouseArea { anchors.fill: parent; onClicked: root.openCompassCal() }
                    }

                    Section { text: qsTr("Круїз-контроль (скрипт cruise.lua на польотнику)") }
                    Text {
                        visible: !root.fcFact("CRZ_EXIT")
                        color: Theme.d("#c9ced3"); font.pixelSize: 14; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        text: qsTr("Параметрів CRZ_* немає: скрипт не встановлено або SCR_ENABLE=0")
                    }
                    Repeater {
                        model: [
                            { n: "CRZ_EXIT",    l: qsTr("Вихід з гальмуванням"),            st: 1,   d: 0, u: "",      sw: true },
                            { n: "CRZ_STK_DZ",  l: qsTr("Поріг руху стіка для виходу"),      st: 1,   d: 0, u: "%",     sw: false },
                            { n: "CRZ_BRK_ANG", l: qsTr("Кут гальмування"),                  st: 1,   d: 0, u: "°",     sw: false },
                            { n: "CRZ_BRK_T",   l: qsTr("Тривалість гальмування"),           st: 0.1, d: 1, u: qsTr("с"), sw: false },
                            { n: "CRZ_ANG_MAX", l: qsTr("Межа нахилу в круїзі (тангаж і крен разом)"), st: 1, d: 0, u: "°", sw: false }
                        ]
                        NumRow {
                            readonly property var fact: root.fcFact(modelData.n)
                            visible: fact !== null
                            label: modelData.l; value: fact ? fact.rawValue : NaN; step: modelData.st
                            decimals: modelData.d; units: modelData.u; isSwitch: modelData.sw
                            onChanged: (v) => { if (fact) fact.rawValue = v }
                        }
                    }
                    Section { text: qsTr("Ефективність польоту (FR-22.1)") }
                    NumRow { label: qsTr("Маса дрона без батареї"); value: root.eff.massG; step: 10; min: 0; max: 20000; units: qsTr("г"); onChanged: (v) => root.eff.massG = v }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: root.eff.totalMassG > 0
                              ? qsTr("Злітна маса з батареєю «%1»: %2 г").arg(QGroundControl.corePlugin.batteries.activeName).arg(Math.round(root.eff.totalMassG))
                              : qsTr("Злітна маса невідома: задайте масу дрона й оберіть батарею з вагою (меню «Батареї»)")
                    }
                    ChoiceRow {
                        label: qsTr("Пропелер (паспорт і оберти беруться з обраного)")
                        choices: root.eff.propNames
                        current: root.eff.propIndex
                        onPicked: (i) => root.eff.propIndex = i
                    }
                    Text { color: Theme.d("#e8e8e8"); font.pixelSize: 15; text: qsTr("Назва пропелера") }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 40; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        TextInput {
                            anchors.fill: parent; anchors.margins: 8
                            color: Theme.d("#ffffff"); font.pixelSize: 15; clip: true
                            text: root.eff.propName
                            onEditingFinished: root.eff.propName = text
                        }
                    }
                    Text { color: Theme.d("#e8e8e8"); font.pixelSize: 15; text: qsTr("Паспорт пари мотор+пропелер, на один мотор: тяга_г:г/Вт; …") }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 40; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        TextInput {
                            anchors.fill: parent; anchors.margins: 8
                            color: Theme.d("#ffffff"); font.pixelSize: 15; clip: true
                            text: root.eff.passport
                            onEditingFinished: root.eff.passport = text
                        }
                    }
                    Text {
                        visible: root.eff.passport === ""
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Паспорта немає: ефективність не показується, лише навантаження")
                    }
                    NumRow { label: qsTr("Максимальні оберти мотора (0 — за виходом)"); value: root.eff.maxRpm; step: 500; min: 0; max: 60000; onChanged: (v) => root.eff.maxRpm = v }
                    NumRow { label: qsTr("Межа зеленої зони навантаження"); value: root.eff.loadGreen; step: 5; min: 10; max: 95; units: "%"; onChanged: (v) => root.eff.loadGreen = v }
                    NumRow { label: qsTr("Межа жовтої зони навантаження"); value: root.eff.loadYellow; step: 5; min: 15; max: 100; units: "%"; onChanged: (v) => root.eff.loadYellow = v }
                    NumRow { label: qsTr("Ефективність: зелена від"); value: root.eff.effGreen; step: 5; min: 10; max: 150; units: "%"; onChanged: (v) => root.eff.effGreen = v }
                    NumRow { label: qsTr("Ефективність: жовта від"); value: root.eff.effYellow; step: 5; min: 10; max: 150; units: "%"; onChanged: (v) => root.eff.effYellow = v }
                }
                ColumnLayout {
                    visible: root.tab === 3
                    Layout.fillWidth: true
                    spacing: 6

                    Section { text: qsTr("Інтерфейс і телеметрія") }
                    ChoiceRow {
                        label: qsTr("Хто задає частоти телеметрії")
                        choices: [qsTr("Авто: станція лише по USB"), qsTr("Завжди станція"), qsTr("Завжди польотник")]
                        current: root.ui ? root.ui.streamPolicy : 0
                        onPicked: (i) => root.ui.streamPolicy = i
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Зараз: %1. Через ELRS частоти має задавати польотник (MAVn_*): станція перевантажить канал ~3,9 кбіт/с.")
                              .arg(root.ui ? root.ui.streamStatus : "—")
                    }
                    Text {
                        Layout.fillWidth: true; Layout.topMargin: 6
                        text: qsTr("Елементи екрана польоту"); color: Theme.d("#e8e8e8"); font.pixelSize: 15
                    }
                    Repeater {
                        model: Theme.hideable
                        CheckRow {
                            label: modelData[1]
                            checked: root.ui ? root.ui.hiddenItems.indexOf(modelData[0]) < 0 : true
                            onToggled: (on) => root.ui.setShown(modelData[0], on)
                        }
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Попередження посередині екрана прибрати не можна. Без панелі Stab-K налаштування відкриває кнопка «Налаштування» праворуч угорі. Перехрестя вимикається окремо нижче.")
                    }
                    ChoiceRow {
                        label: qsTr("Стиль кольорів")
                        choices: Theme.names
                        swatches: Theme.swatches
                        columns: 3
                        current: root.ui ? root.ui.theme : 0
                        onPicked: (i) => root.ui.theme = i
                    }
                    ColorRow {
                        label: qsTr("Колір фону панелей і смуг")
                        colors: Theme.bgChoices
                        names: Theme.bgChoiceNames
                        current: Theme.bg
                        onPicked: (c) => root._ownColour(c, "")
                    }
                    ColorRow {
                        label: qsTr("Колір літер, шкал і рамок")
                        colors: Theme.fgChoices
                        names: Theme.fgChoiceNames
                        current: Theme.fg
                        onPicked: (c) => root._ownColour("", c)
                    }
                    SliderRow {
                        label: qsTr("Прозорість фону смуг (верхньої й нижньої)")
                        value: root.ui ? 100 - root.ui.barOpacityPct : 0
                        min: 0; max: 80; step: 5; units: "%"
                        onMoved: (v) => root.ui.barOpacityPct = 100 - v
                    }
                    SliderRow {
                        label: qsTr("Прозорість фону панелей і шкал")
                        value: root.ui ? 100 - root.ui.panelOpacityPct : 0
                        min: 0; max: 80; step: 5; units: "%"
                        onMoved: (v) => root.ui.panelOpacityPct = 100 - v
                    }
                    SliderRow {
                        label: qsTr("Прозорість фону компаса")
                        value: root.ui ? 100 - root.ui.compassOpacityPct : 65
                        min: 0; max: 100; step: 5; units: "%"
                        onMoved: (v) => root.ui.compassOpacityPct = 100 - v
                    }
                    SliderRow {
                        label: qsTr("Прозорість фону панелі обертів")
                        value: root.ui ? 100 - root.ui.motorsOpacityPct : 60
                        min: 0; max: 100; step: 5; units: "%"
                        onMoved: (v) => root.ui.motorsOpacityPct = 100 - v
                    }
                    SliderRow {
                        label: qsTr("Прозорість літер, шкал і рамок")
                        value: root.ui ? 100 - root.ui.textOpacityPct : 0
                        min: 0; max: 70; step: 5; units: "%"
                        onMoved: (v) => root.ui.textOpacityPct = 100 - v
                    }
                    SliderRow {
                        label: qsTr("Насиченість кольорів стилю")
                        value: root.ui ? root.ui.themeSaturationPct : 100
                        min: 0; max: 200; step: 5; units: "%"
                        onMoved: (v) => root.ui.themeSaturationPct = v
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Вибір кольору фону чи літер вмикає стиль «Власний». Кольори індикації й попереджень (зелений, жовтий, червоний) не змінюються. Прозорість діє лише на екрані польоту, вікна налаштувань лишаються непрозорими.")
                    }
                    ChoiceRow {
                        label: qsTr("Перехрестя (FR-26)")
                        choices: [qsTr("Хрест"), qsTr("Великий хрест"), qsTr("Вимкнено")]
                        current: root.ui ? root.ui.reticleMode : 0
                        onPicked: (i) => root.ui.reticleMode = i
                    }
                    ChoiceRow {
                        label: qsTr("Колір перехрестя")
                        choices: Style.reticleColorNames
                        swatches: Style.reticleColors
                        current: root.ui ? root.ui.reticleColor : 0
                        onPicked: (i) => root.ui.reticleColor = i
                    }
                    NumRow { label: qsTr("Масштаб OSD"); value: root.ui ? root.ui.osdScalePct : 100; step: 10; min: 60; max: 150; units: "%"; onChanged: (v) => root.ui.osdScalePct = v }
                    NumRow { label: qsTr("Розмір авіагоризонту (окремо від OSD)"); value: root.ui ? root.ui.pfdScalePct : 100; step: 10; min: 50; max: 250; units: "%"; onChanged: (v) => root.ui.pfdScalePct = v }
                    NumRow { label: qsTr("Розмір компаса (окремо від OSD)"); value: root.ui ? root.ui.headingScalePct : 100; step: 10; min: 50; max: 200; units: "%"; onChanged: (v) => root.ui.headingScalePct = v }
                    NumRow { label: qsTr("Дані вважаються застарілими через"); value: root.ui ? root.ui.staleSec : 3; step: 1; min: 1; max: 10; units: qsTr("с"); onChanged: (v) => root.ui.staleSec = v }
                    Rectangle {
                        Layout.preferredWidth: 300; Layout.preferredHeight: 36; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        Text { anchors.centerIn: parent; text: qsTr("Повернути панелі на місця"); color: Theme.d("#ffffff"); font.pixelSize: 14 }
                        MouseArea { anchors.fill: parent; onClicked: root.ui.resetLayout() }
                    }

                    Section { text: qsTr("Резервна копія налаштувань") }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Усі налаштування застосунку — батареї, панелі, відео, з'єднання, QGC — в один файл. Збережіть його перед видаленням застосунку і завантажте після встановлення; так само переносяться на інший планшет чи ноутбук.")
                    }
                    RowLayout {
                        spacing: 10
                        Repeater {
                            model: [qsTr("Зберегти у файл"), qsTr("Завантажити з файлу")]
                            Rectangle {
                                Layout.preferredWidth: 200; Layout.preferredHeight: 40; radius: 6; color: Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                                Text { anchors.centerIn: parent; text: modelData; color: Theme.d("#ffffff"); font.pixelSize: 14 }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        root._backupMessage = ""
                                        if (index === 0) {
                                            const d = saveDialogComponent.createObject(root)
                                            d.selectedFile = d.currentFolder + "/" + root.ui.backupFileName()
                                            d.open()
                                        } else if (Qt.platform.os === "android") {
                                            root._backupOk = true
                                            root._backupMessage = qsTr("Відкриваю вибір файлу…")
                                            root.ui.pickImportFile()
                                        } else {
                                            openDialogComponent.createObject(root).open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        visible: root._backupMessage !== ""
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 14; font.bold: true
                        color: root._backupOk ? Theme.d("#7ee081") : Theme.d("#ff6b6b")
                        text: root._backupMessage
                    }
                }
                ColumnLayout {
                    visible: root.tab === 4
                    Layout.fillWidth: true
                    spacing: 6

                    Section { text: qsTr("Зв'язок із камерою") }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Камера під'єднана до бортової мережі, і застосунок керує нею напряму. Політник у цьому не бере участі.")
                    }
                    NumRow {
                        label: qsTr("Керувати камерою"); isSwitch: true
                        value: root._cam && root._cam.enabled ? 1 : 0
                        onChanged: (v) => root._cam.enabled = v >= 0.5
                    }
                    TextRow {
                        label: qsTr("Адреса камери")
                        value: root._cam ? root._cam.host : ""
                        placeholder: "192.168.144.108"
                        onChanged: (v) => root._cam.host = v
                    }
                    NumRow {
                        label: qsTr("Порт команд у камері")
                        value: root._cam ? root._cam.port : 0
                        step: 1; min: 1; max: 65535
                        onChanged: (v) => root._cam.port = v
                    }
                    NumRow {
                        label: qsTr("Наш порт, куди камера відповідає")
                        value: root._cam ? root._cam.rxPort : 0
                        step: 1; min: 1; max: 65535
                        onChanged: (v) => root._cam.rxPort = v
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Камера відповідає не тому, хто спитав, а на свій усталений порт — типово 9004. У Windows вхідні пакети на нього блокує брандмауер, доки не дозволити їх правилом для UDP.")
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 13
                        color: root._cam && root._cam.online ? Theme.d("#7ee081") : Theme.d("#ffbf3a")
                        text: !root._cam ? "" : qsTr("Стан: %1%2%3")
                              .arg(root._cam.status)
                              .arg(root._cam.firmware ? " · " + qsTr("прошивка ") + root._cam.firmware : "")
                              .arg(root._cam.sdState === 1 ? " · SD: " + root._cam.sdText
                                   : (root._cam.sdState === 2 ? " · " + qsTr("SD немає") : ""))
                    }

                    Section { text: qsTr("Відеопотік із камери") }
                    TextRow {
                        label: qsTr("Перший потік (RTSP)")
                        value: root._cam ? root._cam.streamUrl : ""
                        hint: qsTr("Камера віддає відео сама. На перевіреній камері stream=0 — картинка в картинці, stream=1 — тепловізор.")
                        onChanged: (v) => root._cam.streamUrl = v
                    }
                    TextRow {
                        label: qsTr("Другий потік (RTSP)")
                        value: root._cam ? root._cam.streamUrlAlt : ""
                        onChanged: (v) => root._cam.streamUrlAlt = v
                    }
                    RowLayout {
                        spacing: 10
                        Repeater {
                            model: [qsTr("Показувати перший"), qsTr("Показувати другий")]
                            Rectangle {
                                Layout.preferredWidth: 200; Layout.preferredHeight: 40; radius: 6
                                color: streamMa.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c")
                                border.color: Theme.d("#5b5f63")
                                Text { anchors.centerIn: parent; text: modelData; color: Theme.d("#ffffff"); font.pixelSize: 14 }
                                MouseArea {
                                    id: streamMa
                                    anchors.fill: parent
                                    onClicked: {
                                        if (!root._cam || !root._video) return
                                        root._video.rtspUrl.rawValue = index === 0 ? root._cam.streamUrl : root._cam.streamUrlAlt
                                        root._video.videoSource.rawValue = root._video.rtspVideoSource
                                        root._video.streamEnabled.rawValue = 1
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: {
                            const vm = QGroundControl.videoManager
                            if (!vm) return ""
                            const size = vm.videoSize.width > 0 ? vm.videoSize.width + "×" + vm.videoSize.height : qsTr("невідомо")
                            return qsTr("Потік: %1 · кадр %2 · джерело в QGC: %3")
                                   .arg(vm.decoding ? qsTr("іде") : (vm.streaming ? qsTr("з'єднання") : qsTr("немає")))
                                   .arg(size)
                                   .arg(root._video ? root._video.videoSource.rawValue : "")
                        }
                    }
                    NumRow {
                        label: qsTr("Затримка буфера (менше — швидше, але рваніше)")
                        value: root._video ? root._video.rtpJitterLatencyMs.rawValue : 0
                        step: 10; min: 0; max: 500; units: qsTr("мс")
                        onChanged: (v) => root._video.rtpJitterLatencyMs.rawValue = v
                    }
                    CheckRow {
                        label: qsTr("Перепідключати потік самому, коли він обірвався")
                        checked: root._video ? root._video.rtspAutoReconnect.rawValue : false
                        onToggled: (v) => root._video.rtspAutoReconnect.rawValue = v
                    }

                    Section { text: qsTr("Підвіс") }
                    NumRow {
                        label: qsTr("Найнижчий кут (камера вниз)")
                        value: root._cam ? root._cam.pitchMin : -90
                        step: 5; min: -90; max: 0; units: "°"
                        onChanged: (v) => root._cam.pitchMin = v
                    }
                    NumRow {
                        label: qsTr("Найвищий кут (камера вгору)")
                        value: root._cam ? root._cam.pitchMax : 45
                        step: 5; min: 0; max: 120; units: "°"
                        onChanged: (v) => root._cam.pitchMax = v
                    }
                    NumRow {
                        label: qsTr("Швидкість наведення")
                        value: root._cam ? root._cam.aimSpeed : 60
                        step: 5; min: 1; max: 99
                        onChanged: (v) => root._cam.aimSpeed = v
                    }
                    NumRow {
                        label: qsTr("Градусів за секунду на повній швидкості")
                        value: root._cam ? root._cam.degPerSec : 40
                        step: 5; min: 1; max: 200; units: "°/с"
                        onChanged: (v) => root._cam.degPerSec = v
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Камера йде за носом борту. Межі кутів візьміть із паспорта камери. Градуси за секунду потрібні, бо перевірена камера свого кута не повідомляє: застосунок веде кут за часом і швидкістю, і позначає його «~». Заміряйте: повна швидкість, дві секунди, поділіть пройдений кут на дві.")
                    }

                    Section { text: qsTr("Зум") }
                    NumRow {
                        label: qsTr("Найбільша кратність")
                        value: root._cam ? root._cam.zoomMax : 10
                        step: 1; min: 1; max: 100; units: "×"
                        onChanged: (v) => root._cam.zoomMax = v
                    }
                    NumRow {
                        label: qsTr("Секунд від ×1 до кінця")
                        value: root._cam ? root._cam.zoomSweepSec : 6
                        step: 0.5; decimals: 1; min: 0.5; max: 60; units: qsTr("с")
                        onChanged: (v) => root._cam.zoomSweepSec = v
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Перевірена камера кратності не повідомляє, тож показник рахується за часом роботи зуму. Заміряйте секундоміром, скільки йде від ×1 до краю, і впишіть сюди — тоді число на екрані буде близьке до правди. Доки воно рахункове, біля нього стоїть «~».")
                    }

                    Section { text: qsTr("Зображення") }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: qsTr("Прибирання димки")
                            color: Theme.d("#e6e9ec"); font.pixelSize: 14
                            Layout.preferredWidth: 180
                        }
                        Repeater {
                            model: [{ label: qsTr("вимк"), v: 0 }, { label: qsTr("слабке"), v: 1 }, { label: qsTr("сильне"), v: 2 }]
                            Rectangle {
                                Layout.preferredWidth: 86; Layout.preferredHeight: 30; radius: 6
                                color: (root._cam && (root._cam.defog === modelData.v)) ? Theme.d("#2f6b4f") : Theme.d("#1b1f23")
                                border.color: Theme.d("#5b5f63")
                                Text {
                                    anchors.centerIn: parent; text: modelData.label
                                    color: Theme.d("#e6e9ec"); font.pixelSize: 13
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: root._cam.setDefog(modelData.v)
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Кольорова гама тепловізора перемикається кнопкою «ГАМА →» на екрані польоту: камера веде свій перелік гам сама, тож кнопка проходить його по колу.")
                    }

                    Section { text: qsTr("Швидкість підвіса") }
                    SliderRow {
                        label: qsTr("Швидкість")
                        value: root._cam ? root._cam.gimbalSpeed : 75
                        step: 1; min: 1; max: 100
                        onMoved: (v) => root._cam.setGimbalSpeed(v)
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Та сама швидкість, що її задає повзунок у фірмовій програмі камери: від 1 до 100. Вище — різкіші рухи підвіса. У фірмовій програмі стояло 75.")
                    }

                    NumRow {
                        label: qsTr("Вмикати відео, коли камера озветься"); isSwitch: true
                        value: root._cam && root._cam.autoVideo ? 1 : 0
                        onChanged: (v) => root._cam.autoVideo = v >= 0.5
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: qsTr("Доки камера мовчить, відео лишається вимкненим. Інакше застосунок щосекунди пробує відкрити потік, якого немає, і від цього сам стає млявим.")
                    }

                    Section { text: qsTr("Якість відео") }
                    SliderRow {
                        label: qsTr("Бітрейт")
                        value: root._cam && root._cam.bitrateMbit ? root._cam.bitrateMbit : 4
                        step: 1; min: 1; max: 8; units: qsTr("Мбіт/с")
                        onMoved: (v) => root._cam.setBitrate(v)
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: root._cam && root._cam.bitrateMbit
                              ? qsTr("Камера повідомляє %1 Мбіт/с. Вище — чіткіше зображення і більший запис, але й більше навантаження на лінк.").arg(root._cam.bitrateMbit)
                              : qsTr("Вище — чіткіше зображення і більший запис, але й більше навантаження на лінк. Камера ще не повідомила поточне значення.")
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#ffbf3a"); font.pixelSize: 13
                        text: root._cam && root._cam.videoMode.length
                              ? qsTr("Роздільність камера зараз повідомляє як «%1». Фірмова програма дає 1080p, 720p і 640, але яке значення якій роздільності відповідає, з протоколу не видно — тому кнопок тут поки немає. Поставте роздільність фірмовою програмою й скажіть, яке число тут з'явилося: тоді кнопки будуть точні.").arg(root._cam.videoMode)
                              : qsTr("Роздільність камера ще не повідомила. Фірмова програма дає 1080p, 720p і 640; щойно камера відповість, тут з'явиться її значення — і за ним можна буде зробити точні кнопки.")
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                        text: root._cam && root._cam.firmware.length ? qsTr("Прошивка камери: %1").arg(root._cam.firmware) : qsTr("Прошивка камери: невідома — камера ще не відповіла.")
                    }
                }
                ColumnLayout {
                    visible: root.tab === 5
                    Layout.fillWidth: true
                    spacing: 6

                    Section { text: qsTr("Цифровий лінк") }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#ffbf3a"); font.pixelSize: 13
                        text: qsTr("Заготовка. Показники лінку — смуга, затримка, якість — з'являться тут, коли буде опис, як лінк їх віддає.")
                    }

                    Section { text: qsTr("Система стабілізації і позиціонування") }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#ffbf3a"); font.pixelSize: 13
                        text: qsTr("Заготовка. Стан, точність і налаштування з'являться тут, коли буде опис обміну з модулем.")
                    }

                    Section { text: qsTr("Керування з пульта") }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#ffbf3a"); font.pixelSize: 13
                        text: qsTr("Заготовка. Призначення органів пульта з'явиться тут, коли буде відомо, який пульт і як він віддає свої органи.")
                    }
                }
                Item { Layout.preferredHeight: 20 }
            }
        }
    }
}
