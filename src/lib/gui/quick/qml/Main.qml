// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: window

    required property var backend
    property string page: "discover"
    readonly property bool compact: width <= 564
    readonly property int margin: compact ? 15 : width <= 730 ? 24 : width <= 900 ? 28 : 40

    objectName: "quickWindow"
    width: 1010
    height: 688
    minimumWidth: 360
    minimumHeight: 540
    title: "DeskLink"
    color: Theme.surface
    visible: true

    Binding { target: Theme; property: "preference"; value: window.backend.theme }

    function navigate(destination) {
        page = destination
        scroll.contentItem.contentY = 0
    }

    function openDebugLog() {
        if (backend.debugLog)
            debugLogPanel.open()
    }

    Shortcut {
        // Qt maps Ctrl to Command on macOS.
        sequence: "Ctrl+Shift+L"
        context: Qt.WindowShortcut
        autoRepeat: false
        enabled: !!window.backend.debugLog
        onActivated: window.openDebugLog()
    }

    DebugLogSheet {
        id: debugLogPanel
        log: window.backend.debugLog || null
    }

    ControlFeedback {
        anchors.fill: parent
        backend: window.backend
    }

    Navigation {
        id: rail
        backend: window.backend
        page: window.page
        compact: window.compact
        width: window.compact ? parent.width : window.width <= 730 ? 72 : window.width <= 900 ? 184 : 210
        height: window.compact ? rail.compactHeight : parent.height
        onNavigate: destination => window.navigate(destination)
        onOpenControls: controls.open()
    }

    ScrollView {
        id: scroll
        x: window.compact ? 0 : rail.width
        y: window.compact ? rail.height : 0
        width: parent.width - x
        height: parent.height - y
        contentWidth: width
        contentHeight: pages.implicitHeight + 2 * pages.y
        clip: true

        ColumnLayout {
            id: pages
            x: window.margin
            y: window.compact ? 20 : 34
            width: scroll.width - 2 * x
            spacing: 0

            DevicesPage {
                Layout.fillWidth: true
                visible: window.page === "discover" || window.page === "devices"
                backend: window.backend
                discover: window.page === "discover"
                onManualRequested: window.manual()
                onNavigate: destination => window.navigate(destination)
                onCodeCopied: copied.open()
                onPeerSelected: peer => window.selectPeer(peer)
                onForgetRequested: peer => window.forgetPeer(peer)
            }
            ToolsPage {
                Layout.fillWidth: true
                visible: window.page === "settings" || window.page === "diagnostics"
                backend: window.backend
                settings: window.page === "settings"
                onDebugRequested: window.openDebugLog()
                onManualRequested: window.manual()
                onNavigate: destination => window.navigate(destination)
            }
            Loader {
                Layout.fillWidth: true
                active: window.page === "layout"
                visible: active
                sourceComponent: ScreenLayout {
                    backend: window.backend
                    onAddDevice: window.navigate("discover")
                }
            }
            Loader {
                Layout.fillWidth: true
                active: window.page === "spaces"
                visible: active
                sourceComponent: WorkspacesPage {
                    backend: window.backend
                    onShowDevices: window.navigate("devices")
                }
            }
            Loader {
                Layout.fillWidth: true
                active: window.page === "keys"
                visible: active
                sourceComponent: ShortcutsPage {
                    backend: window.backend
                    onAddDevice: window.navigate("discover")
                }
            }
            Loader {
                Layout.fillWidth: true
                active: window.page === "clipboard"
                visible: active
                sourceComponent: ClipboardPage {
                    backend: window.backend
                    onAddDevice: window.navigate("discover")
                    onSending: window.navigate("send")
                }
            }
            Loader {
                Layout.fillWidth: true
                active: window.page === "send"
                visible: active
                sourceComponent: TransfersPage {
                    backend: window.backend
                    onAddDevice: window.navigate("discover")
                }
            }
        }
    }

    IncomingSheet {
        job: window.backend.transfers
        onAcceptedTransfer: window.navigate("send")
    }

    ControlCenter {
        id: controls
        backend: window.backend
        onNavigate: destination => window.navigate(destination)
        onManualRequested: window.manual()
    }

    function manual() {
        address.text = backend.host
        manualSheet.feedback = ""
        manualSheet.open()
        address.forceActiveFocus()
        address.selectAll()
    }

    function selectPeer(peer) {
        if (peer.paired || peer.port)
            pairing.choose(peer)
        else if (peer.host)
            backend.startClient(peer.host)
    }

    PairingSheet {
        id: pairing
        objectName: "pairingSheet"
        backend: window.backend
        onConnectionRequested: window.navigate("devices")
        onDebugRequested: window.openDebugLog()
    }

    function forgetPeer(peer) {
        confirmation.peer = peer
        confirmation.open()
    }

    DfSheet {
        id: manualSheet
        property string feedback
        readonly property bool canPair: !!window.backend.pair
        property var nextPeer: null

        function proceed() {
            if (!visible || !canPair || nextPeer)
                return
            const host = address.text.trim()
            if (!host || (window.backend.validAddress && !window.backend.validAddress(host))) {
                feedback = qsTr("请输入有效的 IP 地址或主机名。")
                address.forceActiveFocus()
                address.selectAll()
                return
            }
            if (window.backend.pairing) {
                feedback = qsTr("正在处理其他请求，请稍后重试。")
                return
            }
            const devices = window.backend.devices
            for (let i = 0; i < devices.length; ++i) {
                if (devices[i].host === host && devices[i].paired) {
                    nextPeer = devices[i]
                    break
                }
            }
            if (!nextPeer)
                nextPeer = {name: host, host: host, port: 24802, paired: false}
            close()
        }

        // Wait until the old popup relinquishes its focus scope.
        onClosed: {
            if (nextPeer) {
                const peer = nextPeer
                nextPeer = null
                pairing.choose(peer)
            }
        }

        contentItem: ColumnLayout {
            spacing: 14
            DfText {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("手动连接")
                font.pixelSize: 21
                font.bold: true
            }
            DfText {
                Layout.fillWidth: true
                color: Theme.muted
                text: manualSheet.canPair
                    ? qsTr("输入对方电脑的 IP 地址或主机名，选择「设备码配对」。对方使用不支持设备码的旧版时，选择「旧版连接」并核对证书指纹。")
                    : qsTr("请输入提供键鼠的电脑的 IP 地址或主机名。")
                wrapMode: Text.Wrap
            }
            DfField {
                id: address
                objectName: "manualAddress"
                Layout.fillWidth: true
                placeholderText: qsTr("IP 地址或主机名")
                Accessible.name: placeholderText
                onTextEdited: manualSheet.feedback = ""
                onAccepted: {
                    if (manualSheet.canPair)
                        manualSheet.proceed()
                    else if (submit.enabled)
                        submit.clicked()
                }
            }
            DfText {
                Layout.fillWidth: true
                visible: !!text
                objectName: "manualFeedback"
                text: manualSheet.feedback
                color: Theme.red
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                DfButton {
                    text: qsTr("取消")
                    Layout.fillWidth: true
                    onClicked: manualSheet.close()
                }
                DfButton {
                    id: submit
                    objectName: "startClient"
                    enabled: !window.backend.running
                    text: manualSheet.canPair ? qsTr("旧版连接") : qsTr("连接")
                    kind: manualSheet.canPair ? "normal" : "primary"
                    Layout.fillWidth: true
                    onClicked: {
                        if (window.backend.startClient(address.text.trim()))
                            manualSheet.close()
                        else
                            manualSheet.feedback = window.backend.error || qsTr("请输入有效的 IP 地址或主机名。")
                    }
                }
                DfButton {
                    id: manualPair
                    objectName: "manualPair"
                    visible: manualSheet.canPair
                    text: qsTr("设备码配对")
                    kind: "primary"
                    compact: manualSheet.width < 380
                    Layout.fillWidth: true
                    onClicked: manualSheet.proceed()
                }
            }
        }
    }

    DfSheet {
        id: confirmation

        property var peer: null
        readonly property bool trust: !!window.backend.peerFingerprint
        readonly property bool registering: !!window.backend.pendingClient
        readonly property bool needed: trust || registering
        closePolicy: Popup.NoAutoClose
        onNeededChanged: needed ? open() : close()
        onClosed: peer = null

        function respond(ok) {
            if (trust)
                window.backend.trustPeer(ok)
            else if (registering)
                window.backend.registerClient(ok)
            else {
                if (ok && peer)
                    window.backend.forgetPeer(peer.host)
                close()
            }
        }

        contentItem: ColumnLayout {
            spacing: 16
            DfText {
                Layout.fillWidth: true
                font.pixelSize: 20
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                text: confirmation.trust ? qsTr("核验对方证书") : confirmation.registering
                    ? qsTr("将电脑加入屏幕排列？") : qsTr("取消配对？")
            }
            DfText {
                Layout.fillWidth: true
                color: Theme.muted
                lineHeight: 1.25
                text: confirmation.trust ? qsTr("旧版连接需验证身份。请在对方电脑查看 SHA-256 证书指纹，完全一致才可信任。")
                    : confirmation.registering ? qsTr("只添加你认识的电脑。") : qsTr("下次连接需要重新配对。")
                wrapMode: Text.Wrap
            }
            DfText {
                visible: confirmation.trust
                Layout.fillWidth: true
                text: qsTr("本机  %1").arg(window.backend.fingerprint)
                color: Theme.muted
                font.pixelSize: 13
                wrapMode: Text.WrapAnywhere
            }
            DfText {
                objectName: "confirmationTarget"
                Layout.fillWidth: true
                text: confirmation.trust ? qsTr("对方  %1").arg(window.backend.peerFingerprint)
                    : window.backend.pendingClient || confirmation.peer?.name || ""
                font.family: "monospace"
                font.pixelSize: 14
                wrapMode: Text.WrapAnywhere
            }
            RowLayout {
                DfButton {
                    Layout.fillWidth: true
                    text: qsTr("取消")
                    onClicked: confirmation.respond(false)
                }
                DfButton {
                    objectName: "confirmPeer"
                    Layout.fillWidth: true
                    kind: confirmation.needed ? "primary" : "danger"
                    text: confirmation.trust ? qsTr("指纹一致，信任") : confirmation.registering ? qsTr("添加") : qsTr("确认移除")
                    onClicked: confirmation.respond(true)
                }
            }
        }
    }

    Popup {
        id: copied
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: parent.height - height - 24
        padding: 12
        contentItem: DfText { text: qsTr("已复制本机设备码"); color: Theme.surface }
        background: Rectangle { color: Theme.ink; radius: 12 }
        onOpened: closeTimer.restart()
        Timer { id: closeTimer; interval: 1800; onTriggered: copied.close() }
    }
}
