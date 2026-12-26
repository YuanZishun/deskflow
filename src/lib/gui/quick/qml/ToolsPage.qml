// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    required property bool settings
    signal manualRequested()
    signal debugRequested()
    signal navigate(string page)
    readonly property bool narrow: width < 470
    spacing: 22

    RowLayout {
        Layout.fillWidth: true
        DfText {
            Layout.fillWidth: true
            font.pixelSize: page.narrow ? 20 : 25
            font.bold: true
            text: page.settings ? qsTr("偏好设置") : qsTr("连接诊断")
        }
        DfButton {
            objectName: "openDebugLog"
            visible: !page.settings && !!page.backend.debugLog
            compact: page.narrow
            text: qsTr("调试日志")
            Accessible.description: Qt.platform.os === "osx" ? "⌘⇧L" : "Ctrl+Shift+L"
            ToolTip.text: Accessible.description
            ToolTip.visible: hovered
            onClicked: page.debugRequested()
        }
        DfButton {
            objectName: "refreshDiagnostics"
            visible: !page.settings
            compact: page.narrow
            text: qsTr("重新检测")
            glyph: page.narrow ? "" : "refresh"
            onClicked: page.backend.diagnose()
        }
    }

    RowLayout {
        visible: page.settings
        Layout.fillWidth: true
        spacing: 12
        Image {
            Layout.preferredWidth: 42
            Layout.preferredHeight: 42
            source: "icons/desklink.svg"
            sourceSize: Qt.size(96, 96)
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            DfText {
                text: "DeskLink"
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }
            DfText {
                objectName: "productAttribution"
                Layout.fillWidth: true
                text: qsTr("基于 Deskflow 的第三方换壳版（非官方）")
                color: Theme.muted
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
    }

    StatusCard {
        Layout.fillWidth: true
        visible: !page.settings
        backend: page.backend
        onManualRequested: page.manualRequested()
    }

    component CheckResult: ColumnLayout {
        id: check

        required property string key
        required property string label
        required property string report
        required property string hint
        Layout.fillWidth: true
        spacing: 6
        DfText { text: check.label; font.weight: Font.DemiBold }
        DfText {
            objectName: check.key + "Status"
            Layout.fillWidth: true
            text: check.report || qsTr("暂无检测结果")
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: 13
            lineHeight: 1.3
        }
        DfText {
            objectName: check.key + "Hint"
            Layout.fillWidth: true
            visible: !!text
            text: check.hint
            wrapMode: Text.Wrap
            color: Theme.dark ? "#ffce78" : "#955200"
            font.pixelSize: 13
            lineHeight: 1.3
        }
    }

    CheckResult {
        visible: !page.settings
        key: "firewall"
        label: qsTr("防火墙")
        report: page.backend.firewallStatus || ""
        hint: page.backend.firewallHint || ""
    }
    CheckResult {
        visible: !page.settings
        key: "keyboard"
        label: qsTr("键盘输入")
        report: page.backend.keyboardStatus || ""
        hint: page.backend.keyboardHint || ""
    }

    GridLayout {
        visible: page.settings
        Layout.fillWidth: true
        columns: page.narrow ? 1 : 2
        rowSpacing: 12

        DfText { text: qsTr("设备名称"); font.weight: Font.DemiBold }
        RowLayout {
            Layout.fillWidth: true
            DfField {
                id: deviceName
                objectName: "localName"
                Layout.fillWidth: true
                enabled: !page.backend.running
                text: page.backend.localName
                Accessible.name: qsTr("设备名称")
                onAccepted: saveName.clicked()
            }
            DfButton {
                id: saveName
                text: qsTr("保存")
                enabled: deviceName.enabled && deviceName.text !== page.backend.localName
                onClicked: page.backend.renameComputer(deviceName.text.trim())
            }
        }
        DfText {
            Layout.columnSpan: parent.columns
            Layout.fillWidth: true
            visible: page.backend.running || !!page.backend.error
            color: page.backend.error ? Theme.red : Theme.muted
            text: page.backend.error || qsTr("请停止共享后再修改设备名称。")
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        DfText {
            visible: !!page.backend.pair
            text: qsTr("允许被发现")
            font.weight: Font.DemiBold
        }
        DfSwitch {
            objectName: "allowDiscovery"
            visible: !!page.backend.pair
            Accessible.name: qsTr("允许被发现")
            checked: page.backend.visibleToPeers
            onClicked: page.backend.setVisibleToPeers(checked)
        }
        DfText {
            visible: !!page.backend.clipboard
            text: qsTr("共享剪贴板")
            font.weight: Font.DemiBold
        }
        DfSwitch {
            visible: !!page.backend.clipboard
            Accessible.name: qsTr("共享剪贴板")
            checked: !!page.backend.clipboard?.enabled
            onClicked: page.backend.clipboard.enabled = checked
        }
        DfText { text: qsTr("显示控制提示"); font.weight: Font.DemiBold }
        DfSwitch {
            Accessible.name: qsTr("显示控制提示")
            checked: page.backend.indicators
            onClicked: page.backend.indicators = checked
        }
        DfText { text: qsTr("屏幕边缘高亮"); font.weight: Font.DemiBold }
        DfSwitch {
            objectName: "edgeGlow"
            Accessible.name: qsTr("屏幕边缘高亮")
            enabled: page.backend.indicators
            opacity: enabled ? 1 : 0.5
            checked: page.backend.indicators && !!page.backend.edgeGlow
            onClicked: page.backend.edgeGlow = checked
        }
        DfText {
            Layout.columnSpan: page.narrow ? 1 : 2
            Layout.fillWidth: true
            color: Theme.muted
            font.pixelSize: 12
            wrapMode: Text.Wrap
            text: !page.backend.indicators ? qsTr("开启控制提示后，可以启用屏幕边缘高亮。")
                : Theme.desktopOverlay ? qsTr("切换控制时，本机各显示器边缘会短暂显示目标电脑的提示颜色。")
                                       : qsTr("当前环境仅在 DeskLink 窗口内显示控制提示和边缘高亮。")
        }
        DfText { text: qsTr("外观"); font.weight: Font.DemiBold }
        RowLayout {
            spacing: 4
            Repeater {
                model: [["auto", qsTr("跟随系统")], ["light", qsTr("浅色")], ["dark", qsTr("深色")]]
                DfButton {
                    required property var modelData
                    objectName: "theme_" + modelData[0]
                    text: modelData[1]
                    compact: page.narrow
                    selected: page.backend.theme === modelData[0]
                    onClicked: page.backend.setTheme(modelData[0])
                }
            }
        }
    }

    ColumnLayout {
        visible: page.settings
        Layout.fillWidth: true
        spacing: 10
        DfText { text: qsTr("控制提示颜色"); font.weight: Font.DemiBold }
        Repeater {
            model: [page.backend.localName].concat(page.backend.devices.filter(d => d.paired || !d.host).map(d => d.name))
            RowLayout {
                id: line
                required property string modelData
                property int selection: page.backend.indicatorColor(modelData)
                Layout.fillWidth: true
                DfText { text: line.modelData; Layout.fillWidth: true }
                Repeater {
                    model: Theme.colors
                    AbstractButton {
                        id: swatch
                        required property int index
                        required property string modelData
                        implicitWidth: 32
                        implicitHeight: 32
                        Accessible.name: [qsTr("蓝色"), qsTr("绿色"), qsTr("紫色"), qsTr("橙色"), qsTr("粉色")][index]
                        onClicked: {
                            page.backend.setIndicatorColor(line.modelData, index)
                            line.selection = index
                        }
                        background: Rectangle {
                            anchors.centerIn: parent
                            width: 23
                            height: width
                            radius: width / 2
                            color: swatch.modelData
                            border.width: swatch.visualFocus ? 2 : 0
                            border.color: Theme.ink
                            DfText {
                                anchors.centerIn: parent
                                text: "✓"
                                color: "white"
                                visible: line.selection === swatch.index
                            }
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10
        RowLayout {
            visible: !page.settings && !!page.backend.permissionStatus
            Layout.fillWidth: true
            DfText { Layout.fillWidth: true; text: qsTr("系统权限"); font.weight: Font.DemiBold }
            DfButton {
                kind: "link"
                text: qsTr("检查辅助功能授权")
                onClicked: page.backend.requestInputAccess()
            }
        }
        DfText {
            objectName: "permissionStatus"
            Layout.fillWidth: true
            visible: !page.settings && !!text
            text: page.backend.permissionStatus || ""
            color: Theme.muted
            wrapMode: Text.Wrap
        }
        DfText {
            visible: !page.settings
            text: page.backend.networkStatus || ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
        }
        DfText {
            objectName: "lanTroubleshooting"
            visible: !page.settings
            Layout.fillWidth: true
            font.pixelSize: 13
            lineHeight: 1.35
            wrapMode: Text.Wrap
            color: Theme.muted
            text: qsTr("找不到设备时，先在「手动连接」中输入对方首页的局域网 IP。若仍无法连接，请检查双方的网络权限和防火墙规则。\n即使使用同一路由器，访客网络或 AP 隔离也可能阻止设备互访。DeskLink 无云中继，若双方互相隔离，请换到允许互访的局域网。")
        }
        RowLayout {
            Layout.fillWidth: true
            DfText {
                Layout.fillWidth: true
                text: qsTr("全部本机地址（含虚拟网卡）")
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            DfButton {
                visible: !page.settings
                kind: "link"
                text: qsTr("修改名称")
                onClicked: page.navigate("settings")
            }
            DfButton {
                visible: !page.settings
                kind: "link"
                text: qsTr("管理连接")
                onClicked: page.navigate("devices")
            }
        }
        TextEdit {
            Layout.fillWidth: true
            text: page.backend.addresses.split(" · ").join("\n") || qsTr("未找到可用的网络地址")
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            font.pixelSize: 14
            color: Theme.muted
            wrapMode: TextEdit.Wrap
        }
        DfText { text: qsTr("本机证书指纹 · SHA-256"); font.weight: Font.DemiBold }
        DfText {
            objectName: "localFingerprint"
            Layout.fillWidth: true
            text: page.backend.fingerprint || qsTr("暂不可用")
            color: Theme.muted
            font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"
            font.pixelSize: 13
            wrapMode: Text.WrapAnywhere
        }
    }

    DfText {
        visible: !page.settings
        text: qsTr("连接记录")
        font.weight: Font.DemiBold
        font.pixelSize: 17
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: !page.settings
        spacing: 12
        DfText {
            visible: !page.backend.history.length
            text: qsTr("暂无记录")
            color: Theme.muted
        }
        Repeater {
            model: page.backend.history
            DfText {
                required property string modelData
                Layout.fillWidth: true
                text: modelData
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
    }
}
