// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic

DfButton {
    required property var backend
    required property string target
    signal requested()

    readonly property bool online: !!target && !!backend.running && !!backend.server && !!backend.connected
        && (target === backend.localName || backend.clients.includes(target))
    readonly property bool current: online && backend.controlTarget === target

    enabled: online && !!backend.canSwitchControl && !current
    kind: current ? "link" : "subtle"
    palette.buttonText: current ? Theme.green : Theme.blue
    palette.disabled.buttonText: current ? Theme.green : Theme.blue
    icon.color: current ? Theme.green : Theme.blue
    opacity: enabled || current ? 1 : 0.55
    glyph: current ? "check" : ""
    text: current ? qsTr("控制中") : target === backend.localName ? qsTr("返回本机") : qsTr("切换控制")
    Accessible.name: qsTr("%1 · %2").arg(text).arg(target)
    ToolTip.text: !online ? qsTr("目标电脑未连接") : qsTr("请使用支持切换的桌面版主机")
    ToolTip.visible: hovered && !enabled && !current

    // A successful request is not a focus change. Only IPC reports the active computer.
    onClicked: {
        if (enabled && backend.switchControl(target))
            requested()
    }
}
