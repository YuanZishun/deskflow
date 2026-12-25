// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

DfSheet {
    id: sheet

    required property var backend
    signal manualRequested()
    signal navigate(string page)

    objectName: "controlPopup"
    width: Math.min(parent.width - 32, 540)
    readonly property bool serving: backend.running && backend.server && backend.connected

    function go(page) {
        close()
        navigate(page)
    }

    contentItem: ScrollView {
        id: scroll
        clip: true
        implicitHeight: Math.min(content.implicitHeight, sheet.parent.height - 2 * sheet.padding - 40)
        contentWidth: availableWidth
        contentHeight: content.implicitHeight

        ColumnLayout {
            id: content
            width: scroll.availableWidth
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                DfText {
                    Layout.fillWidth: true
                    text: qsTr("控制中心")
                    font.bold: true
                    font.pixelSize: 20
                }
                DfText {
                    Layout.maximumWidth: content.width * 0.42
                    text: sheet.backend.workspaces.currentName
                    font.pixelSize: 13
                    color: Theme.muted
                }
                DfButton {
                    Accessible.name: qsTr("关闭控制中心")
                    kind: "link"
                    glyph: "x"
                    onClicked: sheet.close()
                }
            }

            StatusCard {
                Layout.fillWidth: true
                backend: sheet.backend
                onManualRequested: {
                    sheet.close()
                    sheet.manualRequested()
                }
            }

            DfText {
                visible: sheet.backend.connected && !sheet.backend.canSwitchControl
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: 13
                text: sheet.backend.server ? qsTr("当前核心不支持手动切换，请使用新版桌面进程。")
                                           : qsTr("请在提供键鼠的电脑上切换控制目标。")
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: sheet.serving
                spacing: 9
                Repeater {
                    model: sheet.serving ? [sheet.backend.localName].concat(Array.from(sheet.backend.clients)) : []
                    RowLayout {
                        id: row
                        required property string modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 12
                        DeviceArt {
                            Layout.preferredWidth: sheet.width < 420 ? 44 : 54
                            model: row.index === 0 ? "laptop" : "monitor"
                        }
                        DfText {
                            Layout.fillWidth: true
                            font.weight: Font.DemiBold
                            text: row.index === 0 ? qsTr("%1 · 本机").arg(row.modelData) : row.modelData
                        }
                        ControlButton {
                            backend: sheet.backend
                            target: row.modelData
                            objectName: "centerControl_" + target
                            compact: sheet.width < 420
                            onRequested: sheet.close()
                        }
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.rule }
            }

            RowLayout {
                Layout.fillWidth: true
                DfText { Layout.fillWidth: true; text: qsTr("共享剪贴板") }
                DfSwitch {
                    checked: sheet.backend.clipboard.enabled
                    Accessible.name: qsTr("共享剪贴板")
                    onClicked: sheet.backend.clipboard.enabled = checked
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 8
                rowSpacing: 8
                Repeater {
                    model: [["devices", "monitors", qsTr("我的设备")], ["layout", "layout", qsTr("屏幕排列")],
                            ["send", "send", qsTr("文件投送")], ["diagnostics", "pulse", qsTr("连接诊断")]]
                    DfButton {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData[2]
                        glyph: modelData[1]
                        compact: sheet.width < 420
                        onClicked: sheet.go(modelData[0])
                    }
                }
            }
        }
    }
}
