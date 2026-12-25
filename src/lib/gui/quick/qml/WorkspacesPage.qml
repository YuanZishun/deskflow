// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    signal showDevices()
    readonly property var spaces: backend.workspaces
    readonly property bool compact: width < 520
    readonly property bool editable: !backend.running && !spaces.readOnlyReason
    property string feedback: ""
    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Layout.bottomMargin: 8
        DfText {
            Layout.fillWidth: true
            text: qsTr("工作空间")
            font.pixelSize: page.compact ? 21 : 25
            font.weight: Font.DemiBold
        }
        DfButton {
            objectName: "newWorkspace"
            enabled: page.editable
            compact: page.compact
            glyph: "plus"
            text: qsTr("新建空间")
            kind: "primary"
            onClicked: editor.edit("")
        }
    }
    DfText {
        Layout.fillWidth: true
        color: Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        lineHeight: 1.3
        text: qsTr("切换工位时一起恢复屏幕排列、快捷键、键位映射、剪贴板开关和连接地址。")
    }
    DfText {
        Layout.fillWidth: true
        visible: !!text
        wrapMode: Text.Wrap
        text: page.spaces.readOnlyReason || page.feedback
        color: page.spaces.readOnlyReason ? Theme.muted : Theme.red
        font.pixelSize: 13
    }

    Repeater {
        model: page.spaces.entries

        Rectangle {
            id: card
            required property var modelData
            required property int index
            readonly property bool active: modelData.active
            objectName: "workspace_" + index
            Layout.fillWidth: true
            Layout.topMargin: index === 0 ? 7 : 0
            implicitHeight: Math.max(98, row.implicitHeight + 28)
            radius: 14
            border.color: active ? Theme.blue : Theme.edge
            color: active ? Theme.tint : Theme.surface

            RowLayout {
                id: row
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: page.compact ? 10 : 16
                spacing: page.compact ? 4 : 12

                Item {
                    visible: !page.compact
                    implicitWidth: page.width < 630 ? 95 : 122
                    implicitHeight: 66
                    Row {
                        anchors.centerIn: parent
                        spacing: -26
                        DeviceArt { width: page.width < 630 ? 48 : 62 }
                        DeviceArt {
                            visible: card.modelData.count > 0
                            y: 7
                            width: page.width < 630 ? 45 : 56
                            model: "monitor"
                        }
                        DeviceArt {
                            visible: card.modelData.count > 1
                            y: 16
                            width: page.width < 630 ? 41 : 52
                            model: "dark"
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 5
                    Row {
                        id: title
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        DfText {
                            width: Math.max(0, Math.min(implicitWidth, title.width - (status.visible ? status.width + 8 : 0)))
                            height: 22
                            font.weight: Font.DemiBold
                            font.pixelSize: 15
                            text: card.modelData.name
                        }
                        Rectangle {
                            id: status
                            visible: card.active
                            implicitWidth: badge.implicitWidth + 14
                            implicitHeight: 22
                            color: "#191bbc88"
                            radius: 7
                            DfText {
                                id: badge
                                anchors.centerIn: parent
                                color: Theme.green
                                font.pixelSize: 12
                                text: qsTr("当前")
                            }
                        }
                    }
                    DfText {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        color: Theme.muted
                        font.pixelSize: page.compact ? 12 : 13
                        wrapMode: Text.Wrap
                        text: [card.modelData.count ? qsTr("已排列 %1 台").arg(card.modelData.count) : qsTr("仅本机"),
                               card.modelData.split ? qsTr("右侧分区") : qsTr("四向排列"),
                               card.modelData.clipboard ? qsTr("剪贴板开") : qsTr("剪贴板关")].join(" · ")
                    }
                }
                DfButton {
                    objectName: "openWorkspace_" + card.index
                    enabled: card.active || page.editable
                    compact: page.compact
                    text: card.active ? qsTr("查看设备") : qsTr("切换")
                    kind: card.active ? "link" : "subtle"
                    onClicked: {
                        if (card.active)
                            page.showDevices()
                        else
                            page.feedback = page.spaces.activate(card.modelData.name) ? "" : page.spaces.error
                    }
                }
                DfButton {
                    objectName: "editWorkspace_" + card.index
                    enabled: page.editable
                    kind: "link"
                    glyph: "dots"
                    Accessible.name: qsTr("编辑 %1").arg(card.modelData.name)
                    onClicked: editor.edit(card.modelData.name)
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 10
        ColumnLayout {
            Layout.fillWidth: true
            DfText { text: qsTr("当前显示器组合"); font.weight: Font.DemiBold }
            DfText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: 13
                text: !page.spaces.environmentAvailable ? qsTr("系统未提供可识别的显示器信息，请手动切换。")
                    : page.spaces.matchedName ? qsTr("已关联「%1」").arg(page.spaces.matchedName)
                    : qsTr("可与当前工位关联，仅保存组合摘要。")
            }
        }
        DfButton {
            objectName: "bindEnvironment"
            visible: page.spaces.environmentAvailable
            enabled: page.editable
            readonly property bool suggest: !!page.spaces.matchedName && page.spaces.matchedName !== page.spaces.currentName
            text: suggest ? qsTr("切换工位") : page.spaces.matchedName ? qsTr("解除关联") : qsTr("关联当前工位")
            kind: suggest ? "subtle" : "normal"
            compact: page.compact
            onClicked: {
                const ok = suggest ? page.spaces.activate(page.spaces.matchedName)
                                   : page.spaces.bindEnvironment(!page.spaces.matchedName)
                page.feedback = ok ? "" : page.spaces.error
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true
            DfText { text: qsTr("自动切换工作空间"); font.weight: Font.DemiBold }
            DfText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                color: Theme.muted
                font.pixelSize: 13
                wrapMode: Text.Wrap
                text: !page.spaces.reliable ? qsTr("显示器标识不完整，仅建议切换。")
                    : qsTr("下次识别关联组合时切换，共享期间仅提示。")
            }
        }
        DfSwitch {
            objectName: "autoWorkspace"
            checked: page.spaces.automatic
            enabled: page.editable && (checked || page.spaces.reliable)
            Accessible.name: qsTr("自动切换工作空间")
            onClicked: page.feedback = page.spaces.setAutomatic(checked) ? "" : page.spaces.error
        }
    }

    DfSheet {
        id: editor
        property string original
        property string message
        property bool deleting

        function edit(name) {
            original = name
            field.text = name
            deleting = false
            message = ""
            page.feedback = ""
            open()
        }
        function save() {
            if (!page.editable)
                return
            const ok = deleting ? page.spaces.remove(original)
                                : original ? page.spaces.rename(original, field.text) : page.spaces.create(field.text)
            if (ok)
                close()
            else
                message = page.spaces.error
        }
        onOpened: {
            field.forceActiveFocus()
            field.selectAll()
        }

        contentItem: ColumnLayout {
            spacing: 15
            DfText {
                Layout.fillWidth: true
                font.pixelSize: 20
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                text: editor.deleting ? qsTr("删除工作空间？") :
                      editor.original ? qsTr("编辑工作空间") : qsTr("新建工作空间")
            }
            DfText {
                Layout.fillWidth: true
                color: Theme.muted
                wrapMode: Text.Wrap
                text: editor.deleting ? qsTr("将移除「%1」的工位配置。其他空间和已信任的设备不受影响。").arg(editor.original)
                     : editor.original ? qsTr("工作空间名称") : qsTr("复制当前工位的配置，新空间的更改将独立保存。")
            }
            DfField {
                id: field
                objectName: "workspaceName"
                Layout.fillWidth: true
                visible: !editor.deleting
                maximumLength: 40
                placeholderText: qsTr("例如 书房")
                Accessible.name: qsTr("工作空间名称")
                onTextEdited: editor.message = ""
                onAccepted: editor.save()
            }
            DfText {
                Layout.fillWidth: true
                visible: !!text
                color: Theme.red
                font.pixelSize: 13
                wrapMode: Text.Wrap
                text: page.spaces.readOnlyReason || editor.message
            }
            RowLayout {
                DfButton {
                    Layout.fillWidth: true
                    text: qsTr("取消")
                    onClicked: editor.close()
                }
                DfButton {
                    objectName: "saveWorkspace"
                    Layout.fillWidth: true
                    enabled: page.editable
                    kind: editor.deleting ? "danger" : "primary"
                    text: editor.deleting ? qsTr("确认删除") : editor.original ? qsTr("保存") : qsTr("创建并切换")
                    onClicked: editor.save()
                }
            }
            DfButton {
                objectName: "removeWorkspace"
                visible: !editor.deleting && !!editor.original && editor.original !== page.spaces.currentName
                Layout.alignment: Qt.AlignHCenter
                enabled: page.editable
                kind: "danger"
                text: qsTr("删除工作空间")
                onClicked: {
                    editor.message = ""
                    editor.deleting = true
                }
            }
        }
    }
}
