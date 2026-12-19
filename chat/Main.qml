import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HotspotChat

ApplicationWindow {
    width: 640
    height: 720
    visible: true
    title: hotspot.activeHash === "" ? "Hotspot" : "Chat"

    function shortHash(hash) {
        return hash.substring(0, 8)
    }

    HotspotChat {
        id: hotspot
    }

    component DeviceIcon: Item {
        id: icon
        property string kind: "desktop"
        implicitWidth: 40
        implicitHeight: 40

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "#e6e6ee"
        }

        Canvas {
            id: drawing
            anchors.fill: parent
            anchors.margins: 8

            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = "#3c3c46"
                ctx.fillStyle = "#3c3c46"
                ctx.lineWidth = 1.6
                ctx.lineCap = "round"
                ctx.lineJoin = "round"

                var w = width
                var h = height

                if (icon.kind === "laptop") {
                    ctx.strokeRect(w * 0.18, h * 0.06, w * 0.64, h * 0.46)
                    ctx.beginPath()
                    ctx.moveTo(w * 0.04, h * 0.62)
                    ctx.lineTo(w * 0.96, h * 0.62)
                    ctx.lineTo(w * 0.90, h * 0.78)
                    ctx.lineTo(w * 0.10, h * 0.78)
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(w * 0.40, h * 0.70)
                    ctx.lineTo(w * 0.60, h * 0.70)
                    ctx.stroke()
                } else if (icon.kind === "phone") {
                    ctx.beginPath()
                    ctx.moveTo(w * 0.30, h * 0.06)
                    ctx.lineTo(w * 0.70, h * 0.06)
                    ctx.quadraticCurveTo(w * 0.78, h * 0.06, w * 0.78, h * 0.14)
                    ctx.lineTo(w * 0.78, h * 0.86)
                    ctx.quadraticCurveTo(w * 0.78, h * 0.94, w * 0.70, h * 0.94)
                    ctx.lineTo(w * 0.30, h * 0.94)
                    ctx.quadraticCurveTo(w * 0.22, h * 0.94, w * 0.22, h * 0.86)
                    ctx.lineTo(w * 0.22, h * 0.14)
                    ctx.quadraticCurveTo(w * 0.22, h * 0.06, w * 0.30, h * 0.06)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(w * 0.50, h * 0.84, 1.3, 0, Math.PI * 2)
                    ctx.fill()
                } else {
                    ctx.strokeRect(w * 0.08, h * 0.06, w * 0.84, h * 0.56)
                    ctx.beginPath()
                    ctx.moveTo(w * 0.50, h * 0.62)
                    ctx.lineTo(w * 0.50, h * 0.78)
                    ctx.moveTo(w * 0.28, h * 0.82)
                    ctx.lineTo(w * 0.72, h * 0.82)
                    ctx.stroke()
                }
            }

            Component.onCompleted: requestPaint()
        }

        onKindChanged: drawing.requestPaint()
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 12

            ToolButton {
                id: backButton
                visible: hotspot.activeHash !== ""
                onClicked: hotspot.backToLobby()

                contentItem: Item {
                    implicitWidth: 24
                    implicitHeight: 24

                    Canvas {
                        anchors.centerIn: parent
                        width: 18
                        height: 18

                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.reset()
                            ctx.strokeStyle = backButton.palette.text
                            ctx.lineWidth = 2
                            ctx.lineCap = "round"
                            ctx.lineJoin = "round"
                            ctx.beginPath()
                            ctx.moveTo(12, 3)
                            ctx.lineTo(5, 9)
                            ctx.lineTo(12, 15)
                            ctx.stroke()
                        }

                        Component.onCompleted: requestPaint()
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: hotspot.activeHash === "" ? "Hotspot" : shortHash(hotspot.activeHash)
                font.pixelSize: hotspot.activeHash === "" ? 20 : 16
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
                id: row
                required property string hash
                required property string device
                required property string preview
                required property bool previewBold
                required property bool incoming
                required property bool connected
                required property bool self

                width: lobby.width
                height: 72

                onClicked: {
                    if (!row.self)
                        hotspot.openPeer(hash)
                }

                contentItem: RowLayout {
                    spacing: 12

                    DeviceIcon {
                        kind: row.device
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Label {
                            Layout.fillWidth: true
                            text: row.self ? ("you · " + shortHash(row.hash)) : shortHash(row.hash)
                            font.pixelSize: 15
                            color: palette.text
                        }

                        Label {
                            Layout.fillWidth: true
                            text: row.preview
                            elide: Text.ElideRight
                            visible: row.preview !== ""
                            font.bold: row.previewBold
                            color: row.previewBold ? palette.text : palette.placeholderText
                        }
                    }
                }
            }

            footer: Label {
                visible: lobby.count <= 1
                width: lobby.width
                horizontalAlignment: Text.AlignHCenter
                topPadding: 28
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

                delegate: Item {
                    id: messageRow
                    required property string from
                    required property string type
                    required property string text
                    required property string path

                    width: messages.width
                    height: 44

                    Rectangle {
                        id: bubble
                        width: Math.min(messageRow.width * 0.72, 360)
                        height: parent.height
                        anchors.left: from === "local" ? undefined : parent.left
                        anchors.right: from === "local" ? parent.right : undefined
                        anchors.leftMargin: from === "local" ? 0 : 12
                        anchors.rightMargin: from === "local" ? 12 : 0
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
                                text: messageRow.text
                            }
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
