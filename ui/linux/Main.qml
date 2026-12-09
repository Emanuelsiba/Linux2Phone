import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    visible: true
    width: 420
    height: 660
    minimumWidth: 360
    minimumHeight: 560
    title: "Linux2Phone"
    color: "#10131A"

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 18

        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 2
                Label {
                    text: "Linux2Phone"
                    font.pixelSize: 24
                    font.bold: true
                    color: "#F4F7FB"
                }
                Label {
                    text: "Desktop transmitter"
                    font.pixelSize: 13
                    color: "#9BA5B4"
                }
            }
            Item { Layout.fillWidth: true }
            Rectangle {
                width: 12
                height: 12
                radius: 6
                color: appController.transmitting ? "#4ADE80" : "#687386"
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 118
            radius: 18
            color: "#171C26"
            border.width: 1
            border.color: "#262D3A"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                Label {
                    text: "Estado da conexão"
                    font.pixelSize: 13
                    color: "#9BA5B4"
                }
                Label {
                    text: appController.connectionState
                    font.pixelSize: 22
                    font.bold: true
                    color: appController.transmitting ? "#4ADE80" : "#F4F7FB"
                }
                Label {
                    Layout.fillWidth: true
                    text: appController.statusMessage
                    wrapMode: Text.Wrap
                    color: "#BCC5D1"
                }
            }
        }

        Label {
            text: "Modo de conexão"
            font.pixelSize: 14
            font.bold: true
            color: "#F4F7FB"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: ["Wi-Fi", "USB"]
                delegate: Button {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    enabled: !appController.transmitting
                    checkable: true
                    checked: appController.connectionMode === modelData
                    onClicked: appController.setMode(modelData)

                    background: Rectangle {
                        radius: 12
                        color: parent.checked ? "#3B82F6" : "#171C26"
                        border.width: 1
                        border.color: parent.checked ? "#60A5FA" : "#262D3A"
                    }
                    contentItem: Label {
                        text: parent.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: parent.checked ? "#FFFFFF" : "#BCC5D1"
                        font.bold: true
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: appController.connectionMode === "Wi-Fi" ? 172 : 136
            radius: 18
            color: "#171C26"
            border.width: 1
            border.color: "#262D3A"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 10
                ColumnLayout {
                    visible: appController.connectionMode === "Wi-Fi"
                    Layout.fillWidth: true
                    spacing: 5
                    Label {
                        text: "IP do Android"
                        color: "#F4F7FB"
                        font.bold: true
                    }
                    TextField {
                        id: targetAddress
                        Layout.fillWidth: true
                        text: appController.targetAddress
                        placeholderText: "Ex.: 192.168.1.25"
                        enabled: !appController.transmitting
                        color: "#F4F7FB"
                        onEditingFinished: appController.targetAddress = text
                        background: Rectangle {
                            radius: 8
                            color: "#10131A"
                            border.color: "#303848"
                        }
                    }
                    Label {
                        text: "Porta UDP 50005"
                        color: "#9BA5B4"
                        font.pixelSize: 12
                    }
                }
                Label {
                    visible: appController.connectionMode === "USB"
                    Layout.fillWidth: true
                    text: "Ligue o Android por USB, ative a depuração USB e autorize este computador. Inicie a recepção no telefone."
                    wrapMode: Text.Wrap
                    color: "#BCC5D1"
                    font.pixelSize: 12
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: "Volume"
                        color: "#F4F7FB"
                        font.bold: true
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: appController.volume + "%"
                        color: "#9BA5B4"
                    }
                }
                Slider {
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    value: appController.volume
                    onMoved: appController.volume = value
                }
            }
        }

        Item { Layout.fillHeight: true }

        Button {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            text: appController.transmitting ? "Parar transmissão" : "Iniciar transmissão"
            background: Rectangle {
                radius: 14
                color: appController.transmitting ? "#EF4444" : "#2563EB"
            }
            contentItem: Label {
                text: parent.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: "#FFFFFF"
                font.pixelSize: 16
                font.bold: true
            }
            onClicked: {
                if (appController.transmitting)
                    appController.stopTransmission()
                else
                    appController.startTransmission(targetAddress.text)
            }
        }
    }
}
