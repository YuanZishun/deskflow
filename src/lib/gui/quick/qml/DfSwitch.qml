// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic

Switch {
    id: control

    padding: 0
    implicitWidth: 40
    implicitHeight: 34
    indicator: Rectangle {
        anchors.centerIn: parent
        width: 40
        height: 24
        radius: 12
        color: control.checked ? Theme.action : Theme.edge
        border.color: control.visualFocus ? Theme.ink : "transparent"
        Rectangle {
            x: 3 + 16 * control.visualPosition
            y: 3
            width: 18
            height: 18
            radius: 9
            color: "white"
            Behavior on x { NumberAnimation { duration: 120 } }
        }
    }
}
