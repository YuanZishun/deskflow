// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    required property bool discover
    signal manualRequested()
    signal peerSelected(var peer)
    signal forgetRequested(var peer)
    signal navigate(string page)
    signal codeCopied()

    readonly property bool narrow: width < 500
    readonly property var peers: discover ? backend.nearby : backend.devices
    readonly property bool hasPaired: backend.devices.some(device => device.paired)
    spacing: 22

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        DfText {
            Layout.fillWidth: true
            font.pixelSize: page.narrow ? 20 : 25
            font.bold: true
            text: page.discover ? qsTr("发现设备") : qsTr("我的设备")
        }
        DfButton {
            visible: !page.discover && !page.narrow
            text: qsTr("识别屏幕")
            glyph: "identify"
            onClicked: page.backend.identify()
        }
        DfButton {
            objectName: "manualConnect"
            text: qsTr("手动连接")
            glyph: "plus"
            compact: page.narrow
            enabled: !page.backend.running || page.backend.server
            onClicked: page.manualRequested()
        }
        DfButton {
            visible: !page.narrow
            kind: "primary"
            text: page.discover ? qsTr("我的设备") : qsTr("添加设备")
            glyph: page.discover ? "monitors" : "radar"
            onClicked: page.navigate(page.discover ? "devices" : "discover")
        }
    }

    DiscoveryBanner {
        visible: page.discover
        Layout.fillWidth: true
        backend: page.backend
        onCopyRequested: {
            page.backend.copyCode()
            page.codeCopied()
        }
    }

    RowLayout {
        visible: !page.discover
        spacing: 15
        DeviceArt { Layout.preferredWidth: page.narrow ? 48 : 62 }
        ColumnLayout {
            Layout.fillWidth: true
            DfText {
                Layout.fillWidth: true
                text: qsTr("%1 · 本机").arg(page.backend.localName)
                font.weight: Font.DemiBold
                font.pixelSize: 16
            }
            DfText {
                Layout.fillWidth: true
                objectName: "deviceLanAddress"
                text: page.backend.primaryAddress || qsTr("暂无局域网 IPv4")
                maximumLineCount: 2
                font.pixelSize: 13
                color: Theme.muted
                wrapMode: Text.Wrap
            }
        }
        ControlButton {
            visible: page.backend.connected && page.backend.server
            backend: page.backend
            target: page.backend.localName
            objectName: "deviceControlLocal"
            compact: page.narrow
        }
        DfButton {
            kind: "link"
            text: page.narrow ? "" : qsTr("本机设置")
            glyph: page.narrow ? "gear" : ""
            Accessible.name: qsTr("本机设置")
            onClicked: page.navigate("settings")
        }
    }

    StatusCard {
        Layout.fillWidth: true
        backend: page.backend
        showManual: false
        onManualRequested: page.manualRequested()
    }

    Rectangle {
        id: reminder
        objectName: "connectionReminder"
        readonly property string firewall: page.backend.firewallHint || ""
        readonly property string keyboard: page.backend.keyboardHint || ""
        readonly property color amber: Theme.dark ? "#ffce78" : "#955200"
        visible: !!firewall || !!keyboard
        Layout.fillWidth: true
        Layout.topMargin: -10
        implicitHeight: reminderBody.implicitHeight + 24
        color: Qt.alpha(amber, Theme.dark ? 0.09 : 0.055)
        border.color: Qt.alpha(amber, 0.2)
        radius: 14

        ColumnLayout {
            id: reminderBody
            x: 16
            y: 12
            width: parent.width - 32
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                DfText {
                    Layout.fillWidth: true
                    font.weight: Font.DemiBold
                    color: reminder.amber
                    text: !reminder.firewall ? qsTr("键盘提醒")
                        : !reminder.keyboard ? qsTr("防火墙提醒") : qsTr("防火墙和键盘提醒")
                }
                DfButton {
                    objectName: "diagnoseReminder"
                    compact: true
                    kind: "link"
                    glyph: "pulse"
                    text: qsTr("连接诊断")
                    onClicked: page.navigate("diagnostics")
                }
            }
            DfText {
                objectName: "deviceFirewallHint"
                Layout.fillWidth: true
                visible: !!text
                wrapMode: Text.Wrap
                font.pixelSize: 13
                lineHeight: 1.3
                text: reminder.firewall
            }
            DfText {
                objectName: "deviceKeyboardHint"
                Layout.fillWidth: true
                visible: !!text
                wrapMode: Text.Wrap
                font.pixelSize: 13
                lineHeight: 1.3
                text: reminder.keyboard
            }
        }
    }

    DfText {
        visible: !page.discover && page.backend.connected && !page.backend.canSwitchControl
        Layout.fillWidth: true
        color: Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        text: page.backend.server ? qsTr("请使用支持切换控制的新版桌面进程。")
                                  : qsTr("请在提供键鼠的电脑上切换控制目标。")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 9
        DfText {
            font.pixelSize: 17
            font.weight: Font.DemiBold
            text: page.discover ? qsTr("附近的设备") : qsTr("已添加的设备")
        }
        Rectangle {
            implicitWidth: 22
            implicitHeight: 21
            radius: 7
            color: Theme.soft
            DfText {
                anchors.centerIn: parent
                text: page.peers.length
                color: Theme.muted
                font.pixelSize: 12
            }
        }
        Item { Layout.fillWidth: true }
        DfButton {
            objectName: "rescan"
            visible: page.discover
            kind: "link"
            text: qsTr("重新扫描")
            glyph: "refresh"
            onClicked: page.backend.rescan()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.topMargin: 8
        visible: !page.peers.length
        spacing: 10

        DfText {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 16
            font.weight: Font.DemiBold
            text: !page.discover ? qsTr("还没有添加设备")
                : page.backend.discoveryAvailable ? qsTr("没有发现新设备") : qsTr("自动发现暂不可用")
        }
        DfText {
            objectName: "deviceDiscoveryHelp"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: 13
            lineHeight: 1.4
            text: {
                if (!page.discover)
                    return qsTr("前往「发现设备」选择附近的电脑，或用 IP 地址手动连接。")
                const known = page.hasPaired ? qsTr("已配对的电脑请到「我的设备」查看或重新连接。\n") : ""
                if (page.backend.running && !page.backend.server)
                    return known + qsTr("如需连接其他电脑，请先断开当前连接。")
                return known + qsTr("请确认两端在同一网段并开启「允许被发现」。找不到对方时，先试「手动连接」，输入对方的局域网 IP。\n访客网络或 AP 隔离可能阻止互访。DeskLink 无云中继，若设备互相隔离，请换到允许互访的局域网。")
            }
        }
        DfButton {
            objectName: "emptyDevicesAction"
            Layout.alignment: Qt.AlignHCenter
            visible: !page.discover || page.hasPaired
            text: page.discover ? qsTr("查看我的设备") : qsTr("发现设备")
            kind: "subtle"
            onClicked: page.navigate(page.discover ? "devices" : "discover")
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0
        Repeater {
            model: page.peers

            ColumnLayout {
                id: device

                required property var modelData
                Layout.fillWidth: true
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumHeight: 76
                    spacing: page.narrow ? 8 : 16
                    DeviceArt {
                        Layout.preferredWidth: page.narrow ? 44 : 62
                        model: "monitor"
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        DfText {
                            Layout.fillWidth: true
                            text: device.modelData.name
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }
                        DfText {
                            Layout.fillWidth: true
                            text: device.modelData.host || ""
                            color: Theme.muted
                            font.pixelSize: 13
                        }
                    }
                    DfText {
                        visible: !page.discover && (!page.narrow || !page.backend.server || !device.modelData.online)
                        color: device.modelData.online ? Theme.green : Theme.muted
                        text: device.modelData.online ? qsTr("已连接") : qsTr("已断开")
                        font.pixelSize: 12
                    }
                    ControlButton {
                        visible: !page.discover && page.backend.server && !!device.modelData.online
                        objectName: "deviceControl_" + target
                        backend: page.backend
                        target: device.modelData.name
                        compact: page.narrow
                    }
                    DfButton {
                        visible: !device.modelData.online && (device.modelData.host || "").length > 0
                        enabled: !page.backend.running || (page.backend.server && (page.discover || device.modelData.paired))
                        objectName: page.discover ? "pairDevice" : "reconnectDevice"
                        kind: "subtle"
                        text: page.discover && !device.modelData.paired ? qsTr("配对") : qsTr("连接")
                        onClicked: page.peerSelected(device.modelData)
                    }
                    DfButton {
                        visible: !page.discover && !!device.modelData.paired && !page.backend.running
                        kind: "link"
                        glyph: "dots"
                        Accessible.name: qsTr("管理设备")
                        onClicked: page.forgetRequested(device.modelData)
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Theme.rule
                }
            }
        }
    }
}
