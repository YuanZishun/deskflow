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
    signal debugRequested()

    readonly property bool networkBusy: !!backend.pairing
    readonly property bool busy: networkBusy || pairingPending || connectionPending
    readonly property bool extending: !!backend.running && !!backend.server
    readonly property bool idleListener: extending && !backend.connected && !backend.clients?.length
        && !backend.transfers?.active && !backend.pendingClient && !backend.peerFingerprint
    readonly property bool peerAllowed: !backend.running || idleListener
    property bool stoppingListener: false
    property bool pairingPending: false
    property bool connectionPending: false
    property bool formatting: false
    property string lastCode: ""

    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function focusDigits() {
        if (visible && !trusted && !busy)
            digits.forceActiveFocus()
    }

    function recommendedRole() {
        return extending || (!!backend.preferLocalKeyboard && backend.preferLocalKeyboard(host))
    }

    function choose(peer) {
        host = peer.host
        name = peer.name || host
        port = peer.port || 24802
        trusted = !!peer.paired
        localKeyboard = recommendedRole()
        fresh = false
        feedback = ""
        lastCode = ""
        digits.clear()
        open()
        focusDigits()
    }

    function failed(message) {
        pairingPending = false
        connectionPending = false
        feedback = message || qsTr("配对失败，请查看对方最新的设备码并重试。")
        if (!trusted) {
            focusDigits()
            digits.selectAll()
        }
    }

    // Both keyboard input and IME commits update text. A paste can also
    // contain whitespace, separators or full-width digits.
    function checkCode(explicit) {
        if (!visible || trusted || busy || formatting || digits.inputMethodComposing)
            return
        const code = digits.text.replace(/[０-９]/g, ch => String.fromCharCode(ch.charCodeAt(0) - 0xfee0))
                                .replace(/[\s-]/g, "")
        if (!/^[0-9]{0,6}$/.test(code)) {
            digits.clear()
            lastCode = ""
            feedback = qsTr("设备码为 6 位数字，请重新输入。")
            focusDigits()
            return
        }
        if (code !== digits.text) {
            formatting = true
            digits.text = code
            formatting = false
        }
        if (code.length < 6) {
            lastCode = ""
            feedback = explicit ? qsTr("请输满 6 位设备码。") : ""
            if (explicit)
                focusDigits()
            return
        }
        if (code === backend.deviceCode) {
            failed(qsTr("这是本机设备码，请输入对方电脑的设备码。"))
            return
        }
        if (!explicit && lastCode === code)
            return
        feedback = ""
        lastCode = code
        pairingPending = true
        try {
            if (!backend.pair(host, port, code) && pairingPending)
                failed(backend.pairingError || backend.error)
        } catch (exception) {
            // Do not include a code or exception payload in a diagnostic.
            failed(qsTr("未能提交设备码，请检查地址后重试。"))
        }
    }

    function connectSelected() {
        if (!visible || busy || !trusted || stoppingListener)
            return
        feedback = ""
        // Stopping and connecting are separate user actions. A late stop
        // notification must never initiate a connection or change roles.
        if (!localKeyboard && backend.running) {
            if (!idleListener)
                return
            stoppingListener = true
            backend.stop()
            return
        }
        connectionPending = true
        try {
            if (!backend.connectPeer(host, localKeyboard) && connectionPending)
                failed(backend.pairingError || backend.error || qsTr("未能启动连接。"))
        } catch (exception) {
            failed(qsTr("未能提交连接请求，请重试。"))
        }
    }

    onOpened: focusDigits()
    onExtendingChanged: {
        if (!extending && stoppingListener) {
            stoppingListener = false
            feedback = ""
        }
    }
    Timer {
        interval: 10000
        running: sheet.stoppingListener
        onTriggered: sheet.feedback = qsTr("监听尚未停止，请取消并在「连接诊断」检查共享状态。")
    }
    onClosed: {
        stoppingListener = false
        lastCode = ""
        digits.clear()
    }
    onNetworkBusyChanged: {
        if (!networkBusy && pairingPending && backend.pairingError)
            failed(backend.pairingError)
        if (!networkBusy && feedback && !trusted)
            focusDigits()
    }

    Connections {
        target: sheet.backend
        ignoreUnknownSignals: true
        function onPaired(name, host) {
            if (!sheet.visible || !sheet.pairingPending)
                return
            sheet.host = host
            sheet.name = name || host
            sheet.trusted = true
            sheet.pairingPending = false
            sheet.localKeyboard = sheet.recommendedRole()
            sheet.fresh = true
            sheet.feedback = ""
            sheet.lastCode = ""
            digits.clear()
        }
        function onPairingFailed(message) {
            if (sheet.pairingPending)
                sheet.failed(message)
        }
        function onPeerConnectionResult(host, accepted, message) {
            if (!sheet.connectionPending || host !== sheet.host)
                return
            if (!accepted) {
                sheet.failed(message || qsTr("对方未能启动共享，请检查双方的权限和共享状态。"))
                return
            }
            sheet.connectionPending = false
            sheet.close()
            sheet.connectionRequested()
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
            text: sheet.stoppingListener ? qsTr("正在停止本机监听，停止后请确认连接。")
                : sheet.trusted && sheet.idleListener ? qsTr("本机正在等待连接。使用对方的键鼠前，需先停止本机监听，再确认连接。")
                : sheet.trusted && sheet.extending ? qsTr("本机正在共享或处理请求。可选本机键鼠继续共享，添加电脑时现有连接可能短暂中断。")
                : sheet.trusted ? qsTr("你想共用哪台电脑的键盘和鼠标？")
                                : qsTr("请输入对方 DeskLink「发现设备」页上的 6 位设备码。")
        }

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(322, sheet.availableWidth)
            Layout.preferredHeight: 56
            Layout.topMargin: 8
            visible: !sheet.trusted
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
                enabled: !sheet.busy
                onTextChanged: sheet.checkCode(false)
                onInputMethodComposingChanged: {
                    if (!inputMethodComposing)
                        Qt.callLater(sheet.checkCode, false)
                }
                onAccepted: sheet.checkCode(true)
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
                    enabled: !sheet.busy && !sheet.stoppingListener && (index === 0 || sheet.peerAllowed)
                    Accessible.name: modelData
                    selected: sheet.localKeyboard === (index === 0)
                    onClicked: {
                        sheet.feedback = ""
                        sheet.localKeyboard = index === 0
                    }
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
            objectName: "pairingFeedback"
            visible: !sheet.trusted || !!sheet.feedback || sheet.busy
            text: sheet.feedback || (sheet.connectionPending ? (sheet.backend.pairingStatus || qsTr("正在请求连接…"))
                : sheet.pairingPending ? (sheet.backend.pairingStatus || qsTr("正在验证设备码…"))
                : sheet.networkBusy ? qsTr("正在处理其他请求…")
                : !digits.text.length && sheet.backend.visibleToPeers
                    ? qsTr("输满后自动配对。双方能互相发现时，直连失败可自动尝试回连。")
                : qsTr("输满 6 位自动配对，也可按回车或点击「配对」。"))
            color: sheet.feedback ? Theme.red : Theme.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        DfButton {
            Layout.alignment: Qt.AlignHCenter
            objectName: "pairingDebug"
            visible: !!sheet.feedback && !!sheet.backend.debugLog
            text: qsTr("查看调试日志")
            kind: "link"
            onClicked: sheet.debugRequested()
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
                objectName: "submitPairingCode"
                Layout.fillWidth: true
                visible: !sheet.trusted
                enabled: !sheet.busy
                kind: "primary"
                text: sheet.pairingPending ? qsTr("配对中…") : sheet.feedback ? qsTr("重新配对") : qsTr("配对")
                onClicked: sheet.checkCode(true)
            }
            DfButton {
                objectName: "connectPeer"
                Layout.fillWidth: true
                visible: sheet.trusted
                enabled: !sheet.busy && !sheet.stoppingListener && (sheet.localKeyboard || sheet.peerAllowed)
                kind: "primary"
                text: sheet.stoppingListener ? qsTr("正在停止…")
                    : sheet.connectionPending ? qsTr("正在请求…")
                    : !sheet.localKeyboard && sheet.extending ? qsTr("停止本机监听") : qsTr("确认连接")
                onClicked: sheet.connectSelected()
            }
        }
    }
}
