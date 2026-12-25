// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control

    property string kind: "normal"
    property string glyph: ""
    property bool selected: false
    property bool compact: false
    readonly property bool nav: kind === "nav"
    readonly property bool primary: kind === "primary"
    readonly property color foreground: primary ? "white" : kind === "danger" ? Theme.red
        : selected || kind === "link" || kind === "subtle" ? Theme.blue
        : nav ? (Theme.dark ? "#bdc4d0" : "#495364") : Theme.ink

    implicitWidth: Math.max(34, implicitContentWidth + 2 * leftPadding)
    implicitHeight: nav ? 43 : 36
    leftPadding: compact ? 9 : kind === "link" ? 5 : 14
    rightPadding: nav && text ? Math.max(0, width - implicitContentWidth - leftPadding) : leftPadding
    topPadding: 0
    bottomPadding: 0
    spacing: nav ? 12 : 7
    icon.source: glyph ? "assets/" + glyph + ".svg" : ""
    icon.color: foreground
    icon.width: nav ? 19 : 16
    icon.height: nav ? 19 : 16
    palette.buttonText: foreground
    font.pixelSize: nav ? 14 : 13
    font.weight: selected || primary ? Font.DemiBold : Font.Medium
    opacity: enabled ? 1 : 0.5
    hoverEnabled: true
    scale: down ? 0.975 : 1
    Behavior on scale { NumberAnimation { duration: 80 } }

    background: Rectangle {
        radius: 9
        color: {
            if (control.primary)
                return control.hovered ? "#1e54d7" : Theme.action
            if (control.selected)
                return Theme.active
            if (control.kind === "subtle")
                return control.hovered ? Theme.active : Theme.tint
            if (control.hovered && control.enabled)
                return Theme.dark ? "#303645" : "#ebeef5"
            return control.kind === "normal" ? Theme.surface : "transparent"
        }
        border.width: control.visualFocus ? 2 : control.kind === "normal" ? 1 : 0
        border.color: control.visualFocus ? Theme.blue : Theme.edge
    }
}
