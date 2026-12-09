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
                    text: appController.appMode === "Player"
                        ? "Receber áudio"
                        : "Transmitir áudio"
                    font.pixelSize: 13
                    color: "#9BA5B4"
                }
            }
            Item { Layout.fillWidth: true }
            Rectangle {
                width: 12
                height: 12
                radius: 6
                color: appController.transmitting || appController.receiving
                    ? "#4ADE80" : "#687386"
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: ["Player", "Server"]
                delegate: Button {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    enabled: !appController.transmitting && !appController.receiving
                    checkable: true
                    checked: appController.appMode === modelData
                    onClicked: appController.setAppMode(modelData)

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
                    color: appController.transmitting || appController.receiving
                        ? "#4ADE80" : "#F4F7FB"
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
            text: "Ligação"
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
                    enabled: !appController.transmitting && !appController.receiving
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
            visible: appController.appMode === "Server"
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
                        text: "IP do dispositivo Player"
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
                    text: "Ligue o telefone por USB, ative a depuração USB e autorize este computador. Inicie o modo Player no telefone."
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

        Rectangle {
            Layout.fillWidth: true
            visible: appController.appMode === "Player"
                && appController.receiving
            implicitHeight: 150
            radius: 18
            color: "#171C26"
            border.width: 1
            border.color: "#262D3A"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12
                Label {
                    text: appController.playerAddress
                    color: "#F4F7FB"
                    font.pixelSize: 15
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Label {
                    text: "Portas UDP/TCP 50005"
                    color: "#9BA5B4"
                    font.pixelSize: 13
                }
                Label {
                    text: appController.connectionMode === "USB"
                        ? "USB: este computador cria o encaminhamento ADB inverso ao iniciar."
                        : "Wi-Fi: o Server deve usar o IP do Linux e a porta 50005."
                    color: "#BCC5D1"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }

        Item { Layout.fillHeight: true }

        Button {
            visible: appController.appMode === "Server"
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

        Button {
            visible: appController.appMode === "Player"
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            text: appController.receiving ? "Parar Player" : "Iniciar Player"
            background: Rectangle {
                radius: 14
                color: appController.receiving ? "#EF4444" : "#2563EB"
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
                if (appController.receiving)
                    appController.stopReceiving()
                else
                    appController.startReceiving()
            }
        }
    }
}
