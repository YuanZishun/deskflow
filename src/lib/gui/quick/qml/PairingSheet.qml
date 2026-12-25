// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

DfSheet {
    id: sheet

    required property var backend
    property string host
    property string name
    property int port
    property bool trusted
    property bool fresh
    property bool localKeyboard
    property string feedback
    signal connectionRequested()

    readonly property bool busy: !!backend.pairing
    readonly property bool extending: !!backend.running && !!backend.server
    onBusyChanged: {
        if (visible && !trusted && !busy && backend.pairingError)
            failed()
    }
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function choose(peer) {
        host = peer.host
        name = peer.name || peer.host
        port = peer.port || 24802
        trusted = !!peer.paired
        localKeyboard = true
        fresh = false
        feedback = ""
        digits.clear()
        open()
    }

    function failed() {
        feedback = backend.pairingError || qsTr("配对失败，请查看对方最新的设备码并重试。")
        digits.forceActiveFocus()
        digits.selectAll()
    }

    function checkCode() {
        feedback = ""
        const code = digits.text.normalize("NFKC").replace(/[\s-]/g, "")
        if (!/^[0-9]{0,6}$/.test(code)) {
            digits.clear()
            feedback = qsTr("设备码为 6 位数字，请重新输入。")
            return
        }
        if (code !== digits.text)
            digits.text = code
        if (code.length < 6)
            return
        if (code === backend.deviceCode) {
            feedback = qsTr("这是本机设备码，请输入对方电脑的设备码。")
            digits.selectAll()
            return
        }
        if (!backend.pair(host, port, code))
            failed()
    }

    onOpened: {
        if (!trusted)
            digits.forceActiveFocus()
    }
    onClosed: digits.clear()

    Connections {
        target: sheet.backend

        function onPaired(name, host) {
            if (!sheet.visible || sheet.trusted)
                return
            sheet.host = host
            sheet.name = name
            sheet.trusted = true
            sheet.fresh = true
            sheet.feedback = ""
            digits.clear()
        }

    }

    contentItem: ColumnLayout {
        spacing: 13

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 5
            spacing: 17
            DeviceArt { Layout.preferredWidth: 88 }
            Rectangle {
                implicitWidth: 33
                implicitHeight: 33
                radius: 17
                color: sheet.trusted ? "#1ab884" : Theme.tint
                DfText {
                    anchors.centerIn: parent
                    text: sheet.trusted ? "✓" : "↔"
                    color: sheet.trusted ? "white" : Theme.blue
                    font.pixelSize: 18
                }
            }
            DeviceArt { Layout.preferredWidth: 88; model: "monitor" }
        }
        DfText {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: !sheet.trusted ? qsTr("与 %1 配对").arg(sheet.name)
                : sheet.fresh ? qsTr("配对成功") : qsTr("连接 %1").arg(sheet.name)
            font.pixelSize: 21
            font.bold: true
        }
        DfText {
            Layout.fillWidth: true
            color: Theme.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: 13
            text: sheet.trusted && sheet.extending ? qsTr("将这台电脑加入本机的键鼠共享，现有连接会短暂重启。")
                : sheet.trusted ? qsTr("你想共用哪台电脑的键盘和鼠标？")
                                : qsTr("请输入对方 Deskflow 首页上的 6 位设备码。")
        }

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(322, sheet.availableWidth)
            Layout.preferredHeight: 56
            Layout.topMargin: 8
            visible: !sheet.trusted
            enabled: !sheet.busy

            Row {
                id: cells
                anchors.fill: parent
                spacing: 7

                Repeater {
                    model: 6
                    Rectangle {
                        required property int index
                        readonly property bool focused: digits.activeFocus && index === digits.cursorPosition
                        width: (cells.width - 5 * cells.spacing) / 6
                        height: cells.height
                        radius: 10
                        border.width: focused ? 2 : 1
                        border.color: sheet.feedback ? Theme.red : focused ? Theme.blue : Theme.edge
                        color: focused ? Theme.surface : index >= digits.selectionStart && index < digits.selectionEnd
                            ? Theme.active : Theme.soft
                        DfText {
                            anchors.centerIn: parent
                            text: digits.text.charAt(parent.index)
                            font.pixelSize: 27
                            font.weight: Font.DemiBold
                            color: sheet.feedback ? Theme.red : Theme.ink
                        }
                    }
                }
            }
            TextInput {
                id: digits
                objectName: "pairingCode"
                Accessible.name: qsTr("对方的 6 位设备码")
                anchors.fill: parent
                inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                opacity: 0
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.IBeamCursor
                    onClicked: mouse => {
                        digits.forceActiveFocus()
                        digits.cursorPosition = Math.min(digits.text.length, Math.floor(mouse.x * 6 / width))
                    }
                }
                onTextEdited: sheet.checkCode()
                onAccepted: {
                    if (text.length < 6)
                        sheet.feedback = qsTr("请输满 6 位设备码。")
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: sheet.trusted
            spacing: 10
            Repeater {
                model: [sheet.backend.localName, sheet.name]

                DfButton {
                    id: choice
                    required property int index
                    required property string modelData
                    objectName: index ? "peerKeyboard" : "localKeyboard"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 57
                    enabled: index === 0 || !sheet.extending
                    Accessible.name: modelData
                    selected: (sheet.extending || sheet.localKeyboard) === (index === 0)
                    onClicked: sheet.localKeyboard = index === 0
                    contentItem: RowLayout {
                        spacing: 12
                        DeviceArt {
                            model: choice.index === 0 ? "laptop" : "monitor"
                            Layout.preferredWidth: 49
                        }
                        DfText {
                            Layout.fillWidth: true
                            text: choice.index === 0 ? qsTr("%1 · 本机").arg(choice.modelData) : choice.modelData
                            color: choice.foreground
                            font.weight: Font.Medium
                        }
                        Rectangle {
                            implicitWidth: 17
                            implicitHeight: 17
                            radius: 9
                            color: Theme.surface
                            border.color: choice.selected ? Theme.action : Theme.edge
                            border.width: choice.selected ? 5 : 1
                        }
                    }
                }
            }
        }
        DfText {
            Layout.fillWidth: true
            visible: !sheet.trusted || !!sheet.feedback
            text: sheet.feedback || (sheet.busy ? qsTr("正在配对…") : qsTr("输入完整后自动配对"))
            color: sheet.feedback ? Theme.red : Theme.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        RowLayout {
            Layout.topMargin: 5
            DfButton {
                Layout.fillWidth: true
                text: sheet.fresh ? qsTr("稍后连接") : qsTr("取消")
                enabled: !sheet.busy
                onClicked: sheet.close()
            }
            DfButton {
                objectName: "connectPeer"
                Layout.fillWidth: true
                visible: sheet.trusted
                enabled: !sheet.busy
                kind: "primary"
                text: qsTr("确认连接")
                onClicked: {
                    if (sheet.backend.connectPeer(sheet.host, sheet.extending || sheet.localKeyboard)) {
                        sheet.close()
                        sheet.connectionRequested()
                    } else {
                        sheet.feedback = sheet.backend.pairingError || sheet.backend.error || qsTr("未能启动连接。")
                    }
                }
            }
        }
    }
}
