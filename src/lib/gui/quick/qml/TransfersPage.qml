// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    readonly property var job: backend.transfers
    readonly property var peers: backend.devices.filter(peer => peer.paired && peer.host)
    readonly property bool ready: peers.some(peer => peer.host === target)
    readonly property bool narrow: width < 500
    property string target: peers.length === 1 ? peers[0].host : ""
    property url file
    property bool writing: false
    signal addDevice()
    spacing: 18

    FileDialog {
        id: picker
        title: qsTr("选择要发送的文件")
        fileMode: FileDialog.OpenFile
        onAccepted: {
            page.file = selectedFile
            page.writing = false
        }
    }

    FolderDialog {
        id: folder
        title: qsTr("选择要发送的文件夹")
        onAccepted: {
            page.file = selectedFolder
            page.writing = false
        }
    }

    RowLayout {
        Layout.fillWidth: true
        DfText {
            Layout.fillWidth: true
            text: qsTr("文件投送")
            font.bold: true
            font.pixelSize: page.narrow ? 20 : 25
        }
        DfButton {
            visible: !page.job.active
            glyph: "plus"
            text: qsTr("添加设备")
            onClicked: page.addDevice()
        }
    }

    Rectangle {
        visible: !!page.job.status || !!page.job.error
        Layout.fillWidth: true
        implicitHeight: progress.implicitHeight + 36
        color: Theme.tint
        radius: 14
        ColumnLayout {
            id: progress
            anchors.centerIn: parent
            width: parent.width - 36
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    DfText {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: page.job.error || page.job.status
                        color: page.job.error ? Theme.red : Theme.blue
                        font.weight: Font.DemiBold
                    }
                    DfText {
                        visible: !!page.job.status
                        Layout.fillWidth: true
                        text: page.job.peer + " · " + page.job.title + " · " + Qt.locale().formattedDataSize(page.job.size)
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }
                DfButton {
                    objectName: "cancelTransfer"
                    text: page.job.active ? qsTr("取消") : qsTr("关闭")
                    onClicked: page.job.active ? page.job.cancel() : page.job.dismiss()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: page.job.active
                ProgressBar {
                    Layout.fillWidth: true
                    id: bar
                    from: 0
                    to: Math.max(1, page.job.size)
                    value: page.job.transferred
                    background: Rectangle {
                        implicitHeight: 6
                        radius: 3
                        color: Theme.edge
                    }
                    contentItem: Item {
                        implicitHeight: 6
                        Rectangle {
                            width: parent.width * bar.position
                            height: parent.height
                            radius: 3
                            color: Theme.action
                        }
                    }
                }
                DfText { text: Math.round(bar.position * 100) + "%" }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 134
                visible: !!page.job.receivedText
                clip: true
                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: page.job.receivedText
                    wrapMode: TextEdit.Wrap
                    color: Theme.ink
                    background: Rectangle { radius: 10; color: Theme.surface }
                }
            }
        }
    }

    DfText {
        visible: !page.job.active
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: !page.peers.length ? qsTr("先配对一台电脑，再投送文件或文本。") : qsTr("发送至")
        font.pixelSize: 16
        font.weight: Font.DemiBold
    }
    GridLayout {
        Layout.fillWidth: true
        visible: !page.job.active && !!page.peers.length
        columns: Math.min(Math.max(1, Math.floor(page.width / 200)), Math.max(1, page.peers.length))
        columnSpacing: 10
        rowSpacing: 10

        Repeater {
            model: page.peers
            DfButton {
                id: computer
                required property var modelData
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.preferredHeight: 68
                objectName: "sendTo_" + modelData.host
                selected: page.target === modelData.host
                Accessible.name: modelData.name
                onClicked: page.target = modelData.host
                contentItem: RowLayout {
                    spacing: 12
                    DeviceArt { Layout.preferredWidth: 55; model: "monitor" }
                    ColumnLayout {
                        Layout.fillWidth: true
                        DfText {
                            Layout.fillWidth: true
                            text: computer.modelData.name
                            color: computer.foreground
                            font.weight: Font.DemiBold
                        }
                        DfText {
                            Layout.fillWidth: true
                            text: computer.modelData.host
                            font.pixelSize: 12
                            color: Theme.muted
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        visible: !page.job.active && !!page.peers.length
        implicitHeight: chooser.implicitHeight + 42
        radius: 14
        color: drop.containsDrag ? Theme.active : Theme.tint
        border.color: drop.containsDrag ? Theme.blue : Theme.edge

        DropArea {
            id: drop
            anchors.fill: parent
            onEntered: drag => drag.accepted = drag.hasUrls && drag.urls.length === 1
            onDropped: event => {
                if (event.urls.length === 1) {
                    page.file = event.urls[0]
                    page.writing = false
                    event.acceptProposedAction()
                }
            }
        }

        ColumnLayout {
            id: chooser
            anchors.centerIn: parent
            width: parent.width - 32
            spacing: 14
            Image {
                visible: !page.writing
                Layout.alignment: Qt.AlignHCenter
                source: "assets/transfer.svg"
                sourceSize: Qt.size(328, 188)
                Layout.preferredWidth: 164
                Layout.preferredHeight: 94
            }
            DfText {
                visible: !page.writing
                Layout.fillWidth: true
                text: page.file.toString() ? decodeURI(page.file.toString()) : qsTr("将文件或文件夹拖到这里")
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAnywhere
                font.weight: Font.DemiBold
            }
            ScrollView {
                visible: page.writing
                Layout.fillWidth: true
                Layout.preferredHeight: 134
                clip: true
                TextArea {
                    id: draft
                    objectName: "transferText"
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    color: Theme.ink
                    placeholderText: qsTr("输入要发送的文本")
                    placeholderTextColor: Theme.muted
                    background: Rectangle { radius: 10; color: Theme.surface }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8
                DfButton {
                    objectName: "pickFile"
                    glyph: page.narrow ? "" : "plus"
                    compact: page.narrow
                    text: qsTr("选择文件")
                    kind: page.file.toString() || page.writing ? "normal" : "primary"
                    onClicked: picker.open()
                }
                DfButton {
                    objectName: "pickFolder"
                    text: qsTr("文件夹")
                    compact: page.narrow
                    onClicked: folder.open()
                }
                DfButton {
                    text: qsTr("文本")
                    selected: page.writing
                    compact: page.narrow
                    onClicked: {
                        page.writing = !page.writing
                        if (page.writing)
                            draft.forceActiveFocus()
                    }
                }
                DfButton {
                    objectName: "sendTransfer"
                    visible: page.writing || !!page.file.toString()
                    enabled: page.ready && (!page.writing || draft.length > 0)
                    kind: "primary"
                    compact: page.narrow
                    text: qsTr("发送")
                    glyph: page.narrow ? "" : "send"
                    onClicked: {
                        if (page.writing)
                            page.job.sendText(page.target, draft.text)
                        else
                            page.job.sendFile(page.target, page.file)
                    }
                }
            }
        }
    }

    DfText {
        Layout.fillWidth: true
        font.pixelSize: 13
        color: Theme.muted
        wrapMode: Text.Wrap
        lineHeight: 1.35
        text: qsTr("对方确认后才传输内容。文件或文件夹最大 256 MiB，文本最大 64 KiB。文件夹仅发送可见项，最多 128 项、12 层，不支持链接。文件名和目录清单随接收请求发送。")
    }
}
