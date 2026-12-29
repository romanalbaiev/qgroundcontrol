import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

/// The stills and recordings on the camera's own card, listed over the network.
///
/// The camera shares its card as an ordinary network folder, so nothing is streamed here -
/// the files are listed where they lie and copied on request.
Rectangle {
    id: root

    property var media: null            ///< CameraMedia
    property real s: 1

    signal closed()

    color: Theme.c("#f2101316")
    border.color: Theme.c("#5b5f63")
    border.width: 1
    radius: 10 * root.s

    Component.onCompleted: if (media && media.count === 0) media.refresh()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14 * root.s
        spacing: 10 * root.s

        // ------------------------------------------------------------------ title
        RowLayout {
            Layout.fillWidth: true
            spacing: 10 * root.s

            Text {
                text: qsTr("Кадри з камери")
                color: Theme.c("#ffffff")
                font.pixelSize: 17 * root.s
                font.bold: true
            }

            Text {
                visible: !!root.media && root.media.count > 0
                text: qsTr("%1 файлів").arg(root.media ? root.media.count : 0)
                color: Theme.c("#9aa0a6")
                font.pixelSize: 13 * root.s
            }

            Item { Layout.fillWidth: true }

            Text {
                visible: !!root.media && root.media.busy
                text: qsTr("…")
                color: Theme.c("#9aa0a6")
                font.pixelSize: 17 * root.s
            }

            Rectangle {
                width: 28 * root.s; height: 28 * root.s; radius: 6 * root.s
                color: closeMa.pressed ? Theme.c("#2b3035") : Theme.c("#00000000")
                border.color: Theme.c("#5b5f63")
                Text {
                    anchors.centerIn: parent
                    text: "\u2715"
                    color: Theme.c("#ffffff")
                    font.pixelSize: 13 * root.s
                }
                MouseArea {
                    id: closeMa
                    anchors.fill: parent
                    onClicked: root.closed()
                }
            }
        }

        // ------------------------------------------------------------------ state line
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            wrapMode: Text.WordWrap
            font.pixelSize: 12 * root.s
            color: (root.media && root.media.error !== "") ? Theme.c("#ff8a80") : Theme.c("#9aa0a6")
            text: {
                if (!root.media) return ""
                if (root.media.error !== "") return root.media.error
                if (root.media.busy) return qsTr("Читаю теку камери…")
                if (!root.media.reachable) return qsTr("Тека камери не відповідає. На Windows для цього потрібна підтримка SMB 1.0.")
                if (root.media.count === 0) return qsTr("На картці немає файлів")
                return ""
            }
        }

        // ------------------------------------------------------------------ the files
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.media
            spacing: 4 * root.s
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                width: list.width
                height: 40 * root.s
                radius: 6 * root.s
                color: Theme.c("#cc141619")
                border.color: Theme.c("#3a3f44")

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10 * root.s
                    anchors.rightMargin: 8 * root.s
                    spacing: 8 * root.s

                    Text {
                        text: model.isVideo ? "\u25B6" : "\u25A3"
                        color: Theme.c("#9aa0a6")
                        font.pixelSize: 13 * root.s
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: model.name
                            elide: Text.ElideMiddle
                            color: Theme.c("#ffffff")
                            font.pixelSize: 12 * root.s
                        }
                        Text {
                            text: model.sizeText + "  ·  " + Qt.formatDateTime(model.modified, "dd.MM HH:mm")
                            color: Theme.c("#9aa0a6")
                            font.pixelSize: 10 * root.s
                        }
                    }

                    Text {
                        visible: model.haveLocal
                        text: qsTr("збережено")
                        color: Theme.c("#8bc34a")
                        font.pixelSize: 10 * root.s
                    }

                    Rectangle {
                        visible: !model.haveLocal
                        width: 76 * root.s; height: 26 * root.s; radius: 5 * root.s
                        color: dlMa.pressed ? Theme.c("#2b3035") : Theme.c("#1f2327")
                        border.color: Theme.c("#5b5f63")
                        Text {
                            anchors.centerIn: parent
                            text: qsTr("забрати")
                            color: Theme.c("#ffffff")
                            font.pixelSize: 11 * root.s
                        }
                        MouseArea {
                            id: dlMa
                            anchors.fill: parent
                            enabled: !!root.media && !root.media.busy
                            onClicked: root.media.download(model.index)
                        }
                    }
                }
            }
        }

        // ------------------------------------------------------------------ actions
        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * root.s

            Repeater {
                model: [
                    { label: qsTr("Оновити"), act: "refresh" },
                    { label: qsTr("Забрати все"), act: "all" },
                    { label: qsTr("Тека на ПК"), act: "open" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    width: 104 * root.s; height: 30 * root.s; radius: 6 * root.s
                    color: actMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                    border.color: Theme.c("#5b5f63")
                    opacity: (root.media && root.media.busy && modelData.act !== "open") ? 0.45 : 1
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Theme.c("#ffffff")
                        font.pixelSize: 11 * root.s
                    }
                    MouseArea {
                        id: actMa
                        anchors.fill: parent
                        enabled: !!root.media && (!root.media.busy || modelData.act === "open")
                        onClicked: {
                            if (modelData.act === "refresh")   root.media.refresh()
                            else if (modelData.act === "all")  root.media.downloadAll()
                            else                               root.media.openSaveDir()
                        }
                    }
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                visible: !!root.media && root.media.busy
                width: 80 * root.s; height: 30 * root.s; radius: 6 * root.s
                color: cancelMa.pressed ? Theme.c("#2b3035") : Theme.c("#cc141619")
                border.color: Theme.c("#5b5f63")
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Спинити")
                    color: Theme.c("#ffffff")
                    font.pixelSize: 11 * root.s
                }
                MouseArea {
                    id: cancelMa
                    anchors.fill: parent
                    onClicked: root.media.cancel()
                }
            }
        }

        // ------------------------------------------------------------------ where it comes from
        RowLayout {
            Layout.fillWidth: true
            spacing: 6 * root.s

            Text {
                text: qsTr("Тека:")
                color: Theme.c("#6b7075")
                font.pixelSize: 10 * root.s
            }

            Rectangle {
                Layout.fillWidth: true
                height: 24 * root.s
                radius: 4 * root.s
                color: Theme.c("#141619")
                border.color: rootField.activeFocus ? Theme.c("#8ab4f8") : Theme.c("#3a3f44")
                TextInput {
                    id: rootField
                    anchors.fill: parent
                    anchors.leftMargin: 6 * root.s
                    anchors.rightMargin: 6 * root.s
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: Theme.c("#c9ced3")
                    font.pixelSize: 10 * root.s
                    selectByMouse: true
                    text: root.media ? root.media.root : ""
                    onEditingFinished: {
                        if (root.media && text !== root.media.root) {
                            root.media.root = text
                            root.media.refresh()
                        }
                    }
                }
            }
        }
    }
}
