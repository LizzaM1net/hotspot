import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HotspotChat

ApplicationWindow {
    width: 640
    height: 720
    visible: true
    title: hotspot.activeHash === "" ? "Hotspot" : "Chat"

    HotspotChat {
        id: hotspot
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12

            ToolButton {
                visible: hotspot.activeHash !== ""
                text: "Back"
                onClicked: hotspot.backToLobby()
            }

            Label {
                Layout.fillWidth: true
                text: hotspot.activeHash === "" ? "Hotspot" : hotspot.activeHash
                elide: Text.ElideMiddle
                font.pixelSize: hotspot.activeHash === "" ? 20 : 13
                font.bold: hotspot.activeHash === ""
            }
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: hotspot.activeHash === "" ? 0 : 1

        ListView {
            id: lobby

            clip: true
            model: hotspot.peers

            delegate: ItemDelegate {
                required property string hash
                required property string preview
                required property bool previewBold
                required property bool incoming
                required property bool connected

                width: lobby.width
                height: 72

                onClicked: hotspot.openPeer(hash)

                contentItem: ColumnLayout {
                    spacing: 4

                    Label {
                        Layout.fillWidth: true
                        text: hash
                        elide: Text.ElideMiddle
                        font.pixelSize: 14
                    }

                    Label {
                        Layout.fillWidth: true
                        text: preview
                        elide: Text.ElideRight
                        visible: preview !== ""
                        font.bold: previewBold
                        color: previewBold ? palette.text : palette.placeholderText
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: lobby.count === 0
                text: "No peers online"
                color: palette.placeholderText
            }
        }

        ColumnLayout {
            spacing: 0

            ListView {
                id: messages

                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                model: hotspot.messages

                delegate: Rectangle {
                    id: bubble
                    required property string from
                    required property string type
                    required property string text
                    required property string path

                    width: Math.min(messages.width * 0.72, 360)
                    height: 44
                    x: from === "local" ? messages.width - width - 12 : 12
                    radius: 8
                    color: from === "remote" ? "#d8f3dc" : "#dbe7ff"

                    Row {
                        anchors.centerIn: parent
                        spacing: 8

                        Button {
                            visible: type === "file"
                            text: "Open"
                            onClicked: Qt.openUrlExternally(path)
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: bubble.text
                        }
                    }
                }

                DropArea {
                    anchors.fill: parent
                    onDropped: (drop) => hotspot.sendFile(drop.text)
                }
            }

            Button {
                Layout.fillWidth: true
                Layout.margins: 12
                Layout.preferredHeight: 48
                visible: !hotspot.dialogConnected
                enabled: !hotspot.dialogOutgoing && !hotspot.dialogConnecting
                text: hotspot.dialogIncoming ? "Accept" : (hotspot.dialogConnecting ? "Connecting" : (hotspot.dialogOutgoing ? "Waiting for peer" : "Start dialog"))
                onClicked: hotspot.dialogIncoming ? hotspot.acceptDialog() : hotspot.startDialog()
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 12
                visible: hotspot.dialogConnected

                TextField {
                    id: messageText
                    Layout.fillWidth: true
                    placeholderText: "Message"

                    onAccepted: {
                        hotspot.send(text)
                        text = ""
                    }
                }

                Button {
                    text: "Send"
                    onClicked: messageText.accepted()
                }
            }
        }
    }
}
