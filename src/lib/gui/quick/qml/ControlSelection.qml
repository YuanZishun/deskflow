// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: selection

    required property var backend
    required property string suggested
    required property bool compact
    readonly property bool serving: !!backend.running && !!backend.server && !!backend.connected
    readonly property var online: serving ? [backend.localName].concat(Array.from(backend.clients)) : []
    property string chosen: ""
    readonly property string destination: chosen || suggested || online[1] || ""
    onSuggestedChanged: chosen = ""

    GridLayout {
        Layout.fillWidth: true
        columns: selection.compact ? 1 : 2
        rowSpacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                visible: !!selection.backend.controlTarget
                implicitWidth: 7
                implicitHeight: 7
                radius: 4
                color: Theme.green
            }
            DfText {
                visible: !!selection.backend.controlTarget
                text: qsTr("当前控制")
                font.pixelSize: 13
                color: Theme.muted
            }
            DfText {
                Layout.fillWidth: true
                objectName: "currentControlTarget"
                font.weight: Font.DemiBold
                text: selection.backend.controlTarget || selection.backend.status
            }
        }
        RowLayout {
            visible: selection.serving
            Layout.fillWidth: selection.compact
            spacing: 8
            ComboBox {
                id: picker
                Layout.preferredWidth: 175
                Layout.fillWidth: selection.compact
                objectName: "controlDestination"
                Accessible.name: qsTr("控制目标")
                model: selection.online
                currentIndex: selection.online.indexOf(selection.destination)
                displayText: currentIndex < 0 ? qsTr("%1 · 离线").arg(selection.destination)
                    : currentIndex === 0 ? qsTr("%1 · 本机").arg(selection.backend.localName) : selection.destination
                implicitHeight: 36
                font.pixelSize: 13
                palette.buttonText: Theme.ink
                palette.text: Theme.ink
                palette.window: Theme.surface
                palette.base: Theme.surface
                palette.highlight: Theme.active
                palette.highlightedText: Theme.blue
                background: Rectangle {
                    radius: 9
                    color: Theme.surface
                    border.color: picker.activeFocus ? Theme.blue : Theme.edge
                }
                contentItem: DfText {
                    text: picker.displayText
                    leftPadding: 6
                    font.pixelSize: 13
                }
                onActivated: index => selection.chosen = selection.online[index]
            }
            ControlButton {
                objectName: "switchLayoutControl"
                backend: selection.backend
                target: selection.destination
                compact: selection.compact
            }
        }
    }

    DfText {
        visible: selection.serving && !!text
        Layout.fillWidth: true
        color: selection.backend.error ? Theme.red : Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        text: selection.backend.error || (!selection.backend.canSwitchControl
            ? qsTr("当前核心不支持手动切换，请使用新版桌面进程。") : "")
    }
}
