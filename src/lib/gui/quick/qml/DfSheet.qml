// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic

Popup {
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent.width - 32, 432)
    padding: width < 380 ? 18 : 28
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        color: Theme.surface
        radius: 20
        border.color: Theme.edge
    }
    Overlay.modal: Rectangle { color: "#57111b34" }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
    }
}
