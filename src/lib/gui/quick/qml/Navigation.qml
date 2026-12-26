// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: rail

    required property var backend
    required property string page
    required property bool compact
    signal navigate(string page)
    signal openControls()

    readonly property bool collapsed: width < 140 && !compact
    readonly property int compactHeight: sections.filter(entry => entry[3]).length > 4 ? 167 : 115
    readonly property var sections: [
        ["discover", "radar", qsTr("发现设备"), true],
        ["devices", "monitors", qsTr("我的设备"), true],
        ["layout", "layout", qsTr("屏幕排列"), !!backend.layout],
        ["spaces", "stack", qsTr("工作空间"), !!backend.workspaces],
        ["keys", "command", qsTr("快捷操作"), !!backend.shortcuts],
        ["clipboard", "clipboard", qsTr("剪贴板"), !!backend.clipboard],
        ["send", "send", qsTr("文件投送"), !!backend.transfers],
        ["diagnostics", "pulse", qsTr("连接诊断"), true]
    ]
    color: Theme.rail

    Rectangle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: rail.compact ? parent.width : 1
        height: rail.compact ? 1 : parent.height
        color: Theme.rule
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: rail.compact ? 8 : rail.width > 200 ? 14 : 11
        spacing: rail.compact ? 5 : 10

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: rail.compact ? 0 : rail.height > 630 ? 18 : 4
            Layout.bottomMargin: rail.compact ? 0 : rail.height > 630 ? 16 : 4
            Layout.leftMargin: rail.collapsed ? 0 : 10
            spacing: 10

            Image {
                Layout.preferredWidth: rail.compact ? 29 : 36
                Layout.preferredHeight: Layout.preferredWidth
                Layout.alignment: Qt.AlignHCenter
                source: "icons/desklink.svg"
                sourceSize: Qt.size(80, 80)
                Accessible.name: "DeskLink"
            }
            DfText {
                Layout.fillWidth: true
                visible: !rail.collapsed
                text: "DeskLink"
                font.bold: true
                font.pixelSize: rail.compact ? 18 : rail.width < 200 ? 20 : 22
                font.letterSpacing: -0.7
            }
            DfButton {
                visible: rail.compact
                glyph: "gear"
                kind: "nav"
                selected: rail.page === "settings"
                Accessible.name: qsTr("偏好设置")
                onClicked: rail.navigate("settings")
            }
            DfButton {
                visible: rail.compact
                glyph: "pointer"
                kind: "nav"
                Accessible.name: qsTr("控制中心")
                onClicked: rail.openControls()
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: rail.compact ? 4 : 1
            columnSpacing: 2
            rowSpacing: 3

            Repeater {
                model: rail.sections

                DfButton {
                    id: entry
                    required property var modelData
                    required property int index

                    objectName: "nav_" + modelData[0]
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: rail.compact ? 49 : Math.min(43, Math.max(32, (rail.height - 209) / 9))
                    Layout.topMargin: index === 4 && !rail.compact ? 22 : 0
                    visible: !rail.compact || enabled
                    enabled: modelData[3]
                    kind: "nav"
                    selected: rail.page === modelData[0]
                    text: rail.collapsed ? "" : modelData[2]
                    glyph: modelData[1]
                    display: rail.compact ? AbstractButton.TextUnderIcon : AbstractButton.TextBesideIcon
                    font.pixelSize: rail.compact ? 12 : 14
                    leftPadding: rail.compact ? 1 : 14
                    rightPadding: rail.compact || rail.collapsed ? leftPadding : Math.max(0, width - implicitContentWidth - leftPadding)
                    spacing: rail.compact ? 3 : 12
                    Accessible.name: modelData[2]
                    ToolTip.visible: hovered && rail.collapsed
                    ToolTip.text: modelData[2]
                    onClicked: rail.navigate(modelData[0])

                    Rectangle {
                        visible: entry.index === 4 && !rail.compact
                        x: 10
                        y: -12
                        width: parent.width - 20
                        height: 1
                        color: Theme.edge
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(rail.width > 200 ? 64 : 48, Math.max(20, count.implicitWidth + 10))
                        height: 19
                        radius: 6
                        color: Theme.surface
                        visible: !rail.collapsed && !rail.compact && !!count.text
                        DfText {
                            id: count
                            anchors.centerIn: parent
                            width: parent.width - 8
                            horizontalAlignment: Text.AlignHCenter
                            text: entry.index === 1 && rail.backend.devices.length ? String(rail.backend.devices.length)
                                : entry.index === 3 && rail.backend.workspaces ? rail.backend.workspaces.currentName : ""
                            font.pixelSize: entry.index === 3 ? 11 : 12
                            color: entry.foreground
                        }
                    }
                }
            }
        }
        Item { Layout.fillHeight: true; visible: !rail.compact }
        DfButton {
            objectName: "nav_settings"
            visible: !rail.compact
            Layout.fillWidth: true
            kind: "nav"
            glyph: "gear"
            text: rail.collapsed ? "" : qsTr("偏好设置")
            Accessible.name: qsTr("偏好设置")
            selected: rail.page === "settings"
            onClicked: rail.navigate("settings")
        }
        Rectangle {
            visible: !rail.compact
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.edge
        }
        DfButton {
            objectName: "controlCenter"
            visible: !rail.compact
            Layout.fillWidth: true
            Layout.preferredHeight: rail.height > 620 ? 60 : 42
            kind: "nav"
            leftPadding: 7
            Accessible.name: qsTr("控制中心")
            onClicked: rail.openControls()
            contentItem: RowLayout {
                spacing: 9
                DeviceArt {
                    Layout.preferredWidth: rail.width < 200 ? 36 : 40
                    Layout.alignment: Qt.AlignHCenter
                }
                ColumnLayout {
                    visible: !rail.collapsed
                    Layout.fillWidth: true
                    spacing: 3
                    DfText {
                        Layout.fillWidth: true
                        text: rail.backend.controlTarget || rail.backend.localName
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    RowLayout {
                        spacing: 5
                        Rectangle {
                            implicitWidth: 7
                            implicitHeight: 7
                            radius: 4
                            color: rail.backend.connected ? "#1fc186" : rail.backend.running ? Theme.blue : Theme.faint
                        }
                        DfText {
                            Layout.fillWidth: true
                            color: Theme.muted
                            font.pixelSize: 12
                            text: rail.backend.controlTarget ? qsTr("正在控制") : rail.backend.status
                        }
                    }
                }
            }
        }
    }
}
