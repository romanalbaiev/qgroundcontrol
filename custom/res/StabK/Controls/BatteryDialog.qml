import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The pilot's packs: pick the installed one, add, edit, delete. The chosen pack's cells and
// capacity drive the charge and flight-time estimates; its cells and warning / critical voltages
// are written to the FC on choosing it (FcBatterySync, disarmed only).
Rectangle {
    id: root
    property var book
    property var sync
    signal closed()

    color: Theme.d("#99000000")

    property int  _editIndex: -2        ///< -2 list, -1 new pack, >= 0 editing that pack
    property int  _deleteAsk: -1        ///< pack waiting for the second tap on «Видалити?»
    property string _name: ""
    property int  _chem: 0
    property int  _cells: 4
    property real _vFull: 4.2
    property real _vMin: 3.3
    property real _vWarn: 3.6
    property real _vCrit: 3.5
    property real _vArm: 3.7
    property real _capacity: 3300
    property real _flights: 0
    property real _weight: 0

    function startEdit(index) {
        _deleteAsk = -1
        if (index >= 0 && book) {
            const p = book.batteries[index]
            _name = p.name; _chem = p.chemistry; _cells = p.cells; _vFull = p.vFull; _vMin = p.vMin
            _vWarn = p.vWarn; _vCrit = p.vCrit; _vArm = p.vArm
            _capacity = p.capacity; _weight = p.weight; _flights = p.flights
        } else {
            _name = ""; _chem = 0; _cells = 4; _capacity = 3300; _weight = 0; _flights = 0
            setChemistry(0)
        }
        _editIndex = index
    }
    function setChemistry(c) {
        _chem = c
        const lim = book.defaultLimits(c)
        _vFull = lim.vFull; _vMin = lim.vMin; _vWarn = lim.vWarn; _vCrit = lim.vCrit; _vArm = lim.vArm
    }
    function save() {
        const pack = { name: nameField.text, chemistry: _chem, cells: _cells, vFull: _vFull, vMin: _vMin,
                       vWarn: _vWarn, vCrit: Math.min(_vCrit, _vWarn - 0.05), vArm: Math.max(_vArm, _vWarn + 0.05),
                       capacity: Math.round(_capacity), weight: Math.round(_weight),
                       flights: Math.round(_flights) }
        if (_editIndex >= 0) {
            book.update(_editIndex, pack)
        } else {
            book.add(pack)
        }
        _editIndex = -2
    }

    // Number typed on the keypad (capacity, weight): ± steps would take dozens of taps
    component NumField: RowLayout {
        id: nf
        property string label
        property real   value: 0
        property string units
        property int    maxValue: 100000
        signal edited(real v)
        Layout.fillWidth: true
        spacing: 10
        Text { Layout.fillWidth: true; text: nf.label; color: Theme.d("#e8e8e8"); font.pixelSize: 15; wrapMode: Text.WordWrap }
        TextField {
            Layout.preferredWidth: 130; Layout.preferredHeight: 44
            horizontalAlignment: TextInput.AlignRight
            inputMethodHints: Qt.ImhDigitsOnly
            validator: IntValidator { bottom: 0; top: nf.maxValue }
            text: Math.round(nf.value).toString()
            color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true
            background: Rectangle { radius: 6; color: Theme.d("#1b1e21"); border.color: parent.activeFocus ? Theme.d("#2563eb") : Theme.d("#5b5f63") }
            onTextEdited: if (acceptableInput) nf.edited(parseInt(text))
        }
        Text { Layout.preferredWidth: 70; text: nf.units; color: Theme.d("#b8bcc2"); font.pixelSize: 14 }
    }

    onVisibleChanged: { _editIndex = -2; _deleteAsk = -1 }

    MouseArea { anchors.fill: parent; onClicked: root.closed() }

    Rectangle {
        anchors.centerIn: parent
        width:  Math.min(parent.width - 40, 640)
        height: Math.min(parent.height - 40, 760)
        radius: 10
        color:  Theme.d("#f00d0f11")
        border.color: Theme.d("#5b5f63")
        MouseArea { anchors.fill: parent }   // swallow clicks

        Text { x: 20; y: 16; text: qsTr("Батареї"); color: Theme.d("#ffffff"); font.pixelSize: 22; font.bold: true }
        Rectangle {
            x: parent.width - 60; y: 10; width: 44; height: 44; radius: 6; color: Theme.d("#24282c")
            Mark { anchors.centerIn: parent; kind: "cross"; size: 18 }
            MouseArea { anchors.fill: parent; onClicked: root.closed() }
        }

        Flickable {
            x: 20; y: 64
            width: parent.width - 40; height: parent.height - 80
            contentHeight: col.implicitHeight
            clip: true

            ColumnLayout {
                id: col
                width: parent.width
                spacing: 8

                Text {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#c9ced3"); font.pixelSize: 13
                    text: qsTr("Оберіть встановлену батарею: її хімія, банки, межі напруги й ємність задають заряд і залишок часу, а вага — масу для оцінки ефективності. Під час вибору (лише роззброєний дрон) у політник записуються банки й напруги попередження: BATT_LOW/CRT/ARM_VOLT, BATT_CAPACITY, OSD_CELL_COUNT, OSD_W_AVGCELLV, OSD_W_BATVOLT, MOT_BAT_VOLT_MAX/MIN. Дії при розряді (BATT_FS_*) не змінюються.")
                }
                // ---------------- the pack's values in the FC ----------------
                RowLayout {
                    visible: root._editIndex === -2 && root.sync
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 14
                        readonly property int st: root.sync ? root.sync.state : 0
                        color: st === 2 ? Theme.d("#5DCAA5") : (st === 3 ? Theme.d("#EF9F27") : (st === 5 ? Theme.d("#E24B4A") : Theme.d("#c9ced3")))
                        text: qsTr("Політник: %1").arg(root.sync ? root.sync.statusText : "")
                    }
                    Rectangle {
                        Layout.preferredWidth: 150; Layout.preferredHeight: 44; radius: 8
                        opacity: root.sync && root.sync.canWrite ? 1 : 0.4
                        color: writeArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                        Text { anchors.centerIn: parent; text: qsTr("Записати"); color: Theme.d("#ffffff"); font.pixelSize: 15; font.bold: true }
                        MouseArea { id: writeArea; anchors.fill: parent; enabled: root.sync && root.sync.canWrite; onClicked: root.sync.write() }
                    }
                }

                // ---------------- list ----------------
                Repeater {
                    model: root._editIndex === -2 && root.book ? root.book.batteries : []
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 64
                        radius: 8
                        readonly property bool active: root.book && root.book.activeIndex === index
                        color: active ? Theme.d("#1e3a5f") : (rowArea.pressed ? Theme.d("#2b3035") : Theme.d("#1b1e21"))
                        border.color: active ? Theme.d("#2563eb") : Theme.d("#3a3f44")

                        MouseArea { id: rowArea; anchors.fill: parent; onClicked: { root._deleteAsk = -1; root.book.activeIndex = index } }

                        Rectangle {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            width: 22; height: 22; radius: 11; color: "transparent"; border.color: Theme.d("#ffffff"); border.width: 2
                            Rectangle { anchors.centerIn: parent; width: 12; height: 12; radius: 6; color: Theme.d("#6cc4ff"); visible: parent.parent.active }
                        }
                        Column {
                            x: 48; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 48 - buttons.width - 16
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: Theme.d("#ffffff"); font.pixelSize: 17; font.bold: true }
                            Text {
                                width: parent.width; elide: Text.ElideRight; color: Theme.d("#b8bcc2"); font.pixelSize: 13
                                text: qsTr("%1 %2S · %3 мА·год · %4 · %5–%6 В · польотів: %7")
                                      .arg(modelData.chemistryName).arg(modelData.cells).arg(modelData.capacity)
                                      .arg(modelData.weight > 0 ? modelData.weight + qsTr(" г") : qsTr("вага —"))
                                      .arg(modelData.vMin.toFixed(2)).arg(modelData.vFull.toFixed(2)).arg(modelData.flights)
                                      + (modelData.lastUsed ? " · " + modelData.lastUsed : "")
                            }
                        }
                        Row {
                            id: buttons
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Rectangle {
                                width: 86; height: 44; radius: 6; color: editArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                                Text { anchors.centerIn: parent; text: qsTr("Змінити"); color: Theme.d("#ffffff"); font.pixelSize: 14 }
                                MouseArea { id: editArea; anchors.fill: parent; onClicked: root.startEdit(index) }
                            }
                            Rectangle {
                                readonly property bool asking: root._deleteAsk === index
                                width: asking ? 104 : 44; height: 44; radius: 6
                                color: asking ? Theme.d("#e5484d") : (delArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c")); border.color: asking ? Theme.d("#e5484d") : Theme.d("#5b5f63")
                                Text { anchors.centerIn: parent; visible: parent.asking; text: qsTr("Видалити?"); color: Theme.d("#ffffff"); font.pixelSize: 14 }
                                Mark { anchors.centerIn: parent; visible: !parent.asking; kind: "cross"; size: 14 }
                                MouseArea {
                                    id: delArea; anchors.fill: parent
                                    onClicked: {
                                        if (parent.asking) { root._deleteAsk = -1; root.book.remove(index) }
                                        else { root._deleteAsk = index }
                                    }
                                }
                            }
                        }
                    }
                }

                // no pack chosen: the FC parameters are used
                Rectangle {
                    visible: root._editIndex === -2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 52
                    radius: 8
                    readonly property bool active: !root.book || root.book.activeIndex < 0
                    color: active ? Theme.d("#1e3a5f") : (noneArea.pressed ? Theme.d("#2b3035") : Theme.d("#1b1e21"))
                    border.color: active ? Theme.d("#2563eb") : Theme.d("#3a3f44")
                    MouseArea { id: noneArea; anchors.fill: parent; onClicked: { root._deleteAsk = -1; root.book.activeIndex = -1 } }
                    Rectangle {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 22; height: 22; radius: 11; color: "transparent"; border.color: Theme.d("#ffffff"); border.width: 2
                        Rectangle { anchors.centerIn: parent; width: 12; height: 12; radius: 6; color: Theme.d("#6cc4ff"); visible: parent.parent.active }
                    }
                    Text {
                        x: 48; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 60; wrapMode: Text.WordWrap
                        text: qsTr("Не обрано — брати з польотника (BATT_CAPACITY)"); color: Theme.d("#e8e8e8"); font.pixelSize: 15
                    }
                }

                Rectangle {
                    visible: root._editIndex === -2
                    Layout.fillWidth: true; Layout.preferredHeight: 48; Layout.topMargin: 6
                    radius: 8; color: addArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                    Text { anchors.centerIn: parent; text: qsTr("+ Додати батарею"); color: Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true }
                    MouseArea { id: addArea; anchors.fill: parent; onClicked: root.startEdit(-1) }
                }

                // ---------------- editor ----------------
                Text {
                    visible: root._editIndex > -2
                    text: root._editIndex >= 0 ? qsTr("Змінити батарею") : qsTr("Нова батарея")
                    color: Theme.d("#6cc4ff"); font.pixelSize: 18; font.bold: true; Layout.topMargin: 4
                }
                Text { visible: root._editIndex > -2; text: qsTr("Назва"); color: Theme.d("#e8e8e8"); font.pixelSize: 15 }
                TextField {
                    id: nameField
                    visible: root._editIndex > -2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    text: root._name
                    placeholderText: qsTr("напр. «Б3 Tattu 3300»")
                    color: Theme.d("#ffffff"); placeholderTextColor: Theme.d("#80868b"); font.pixelSize: 17
                    background: Rectangle { radius: 6; color: Theme.d("#1b1e21"); border.color: nameField.activeFocus ? Theme.d("#2563eb") : Theme.d("#5b5f63") }
                }
                ChoiceRow {
                    visible: root._editIndex > -2
                    label: qsTr("Хімія (задає криву заряду й типові межі напруги)")
                    choices: root.book ? root.book.chemistries : []
                    current: root._chem
                    onPicked: (i) => root.setChemistry(i)
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Кількість банок")
                    value: root._cells; step: 1; min: 1; max: 14; units: "S"
                    onChanged: (v) => root._cells = v
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Напруга повної банки")
                    value: root._vFull; step: 0.01; decimals: 2; min: 2.5; max: 4.5; units: qsTr("В")
                    onChanged: (v) => root._vFull = v
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Мінімальна напруга банки")
                    value: root._vMin; step: 0.05; decimals: 2; min: 2.0; max: root._vFull - 0.1; units: qsTr("В")
                    onChanged: (v) => root._vMin = v
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Попередження, на банку (BATT_LOW_VOLT, окуляри)")
                    value: root._vWarn; step: 0.05; decimals: 2; min: 2.2; max: root._vFull - 0.1; units: qsTr("В")
                    onChanged: (v) => { root._vWarn = v; if (root._vCrit > v - 0.05) root._vCrit = v - 0.05; if (root._vArm < v + 0.05) root._vArm = v + 0.05 }
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Критична, на банку (BATT_CRT_VOLT), завжди нижча")
                    value: root._vCrit; step: 0.05; decimals: 2; min: 2.1; max: root._vWarn - 0.05; units: qsTr("В")
                    onChanged: (v) => root._vCrit = v
                }
                NumRow {
                    visible: root._editIndex > -2
                    label: qsTr("Мінімум для арму, на банку (BATT_ARM_VOLT), вища за попередження")
                    value: root._vArm; step: 0.05; decimals: 2; min: root._vWarn + 0.05; max: root._vFull; units: qsTr("В")
                    onChanged: (v) => root._vArm = v
                }
                NumField {
                    visible: root._editIndex > -2
                    label: qsTr("Реальна ємність (виміряна)")
                    value: root._capacity; maxValue: 100000; units: qsTr("мА·год")
                    onEdited: (v) => root._capacity = v
                }
                NumField {
                    visible: root._editIndex > -2
                    label: qsTr("Вага батареї")
                    value: root._weight; maxValue: 20000; units: qsTr("г")
                    onEdited: (v) => root._weight = v
                }
                NumField {
                    visible: root._editIndex >= 0
                    label: qsTr("Польотів (рахується кожен арм; 0 — обнулити)")
                    value: root._flights; maxValue: 100000; units: qsTr("шт.")
                    onEdited: (v) => root._flights = v
                }
                Text {
                    visible: root._editIndex > -2
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.d("#80868b"); font.pixelSize: 12
                    text: qsTr("Пак: %1–%2 В, попередження %3 В, критична %4 В, арм від %5 В. Вагу дрона без батареї задайте в налаштуваннях, розділ «Ефективність польоту».")
                          .arg((root._vMin * root._cells).toFixed(1)).arg((root._vFull * root._cells).toFixed(1))
                          .arg((root._vWarn * root._cells).toFixed(1)).arg((root._vCrit * root._cells).toFixed(1))
                          .arg((root._vArm * root._cells).toFixed(1))
                }
                RowLayout {
                    visible: root._editIndex > -2
                    Layout.fillWidth: true; Layout.topMargin: 8
                    spacing: 10
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 48; radius: 8
                        color: saveArea.pressed ? Theme.d("#1d4ed8") : Theme.d("#2563eb")
                        Text { anchors.centerIn: parent; text: qsTr("Зберегти"); color: Theme.d("#ffffff"); font.pixelSize: 16; font.bold: true }
                        MouseArea { id: saveArea; anchors.fill: parent; onClicked: root.save() }
                    }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 48; radius: 8
                        color: cancelArea.pressed ? Theme.d("#3a3f44") : Theme.d("#24282c"); border.color: Theme.d("#5b5f63")
                        Text { anchors.centerIn: parent; text: qsTr("Скасувати"); color: Theme.d("#ffffff"); font.pixelSize: 16 }
                        MouseArea { id: cancelArea; anchors.fill: parent; onClicked: root._editIndex = -2 }
                    }
                }
            }
        }
    }
}
