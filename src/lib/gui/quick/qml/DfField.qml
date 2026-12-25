// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic

TextField {
    padding: 12
    selectByMouse: true
    font.pixelSize: 14
    color: Theme.ink
    placeholderTextColor: Theme.faint
    background: Rectangle {
        radius: 9
        color: Theme.surface
        border.width: parent.activeFocus ? 2 : 1
        border.color: parent.activeFocus ? Theme.blue : Theme.edge
    }
}
