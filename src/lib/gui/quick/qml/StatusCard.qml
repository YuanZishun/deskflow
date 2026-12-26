// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card

    required property var backend
    signal manualRequested()
    property bool showManual: true
    readonly property bool failed: backend.error.length > 0
    readonly property color accent: failed ? Theme.red : backend.connected ? Theme.green : Theme.blue
    color: Qt.alpha(accent, 0.06)
    border.color: Qt.alpha(accent, 0.16)
    radius: 14
    implicitHeight: content.implicitHeight + 32

    GridLayout {
        id: content

        y: 16
        x: 18
        width: parent.width - 36
        columns: width < 460 ? 1 : 2
        rowSpacing: 12

        ColumnLayout {
            Layout.fillWidth: true

            DfText {
                Layout.fillWidth: true
                objectName: "connectionStatus"
                text: card.backend.status
                font.pixelSize: 16
                font.weight: Font.DemiBold
                color: card.accent
            }
            DfText {
                objectName: "connectionError"
                Layout.fillWidth: true
                color: card.failed ? Theme.red : Theme.muted
                font.pixelSize: 13
                text: {
                    if (card.failed)
                        return card.backend.error
                    if (!card.backend.running)
                        return qsTr("可共享本机键鼠，或连接另一台电脑。")
                    if (!card.backend.server)
                        return qsTr("目标地址  %1").arg(card.backend.host)
                    return card.backend.primaryAddress ? qsTr("本机地址  %1").arg(card.backend.primaryAddress)
                                                       : qsTr("暂无局域网 IPv4，请在「连接诊断」查看其他地址。")
                }
                lineHeight: 1.25
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            DfButton {
                objectName: "stopCore"
                text: card.backend.connected ? qsTr("断开连接") : qsTr("停止")
                visible: card.backend.running
                onClicked: card.backend.stop()
            }
            DfButton {
                text: qsTr("手动连接")
                visible: card.showManual && !card.backend.running
                compact: true
                onClicked: card.manualRequested()
            }
            DfButton {
                objectName: "startServer"
                text: qsTr("共享本机键鼠")
                visible: !card.backend.running
                compact: true
                kind: "primary"
                onClicked: card.backend.startServer()
            }
        }
    }
}
