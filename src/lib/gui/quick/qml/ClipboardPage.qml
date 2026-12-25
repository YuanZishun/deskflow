// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    readonly property var rules: backend.clipboard
    readonly property bool narrow: width < 540
    readonly property var directions: [
        ["both", qsTr("双向"), qsTr("与所选电脑互相复制和粘贴")],
        ["send", qsTr("仅发送"), qsTr("只允许从本机复制到对方")],
        ["receive", qsTr("仅接收"), qsTr("只允许从对方复制到本机")],
        ["off", qsTr("关闭"), qsTr("暂停与这台电脑的所有共享")]
    ]
    property string selected
    property var current: ({})
    readonly property var excluded: current.excluded || []
    readonly property bool canSend: !!selected && rules.enabled && !rules.paused
        && ["send", "both"].includes(current.direction) && backend.server && backend.connected
        && backend.clients.includes(selected) && !backend.transfers.active
        && (!excluded.length || rules.sourceSupported)
    signal addDevice()
    signal sending()
    property string feedback
    spacing: 21

    function refresh() {
        if (!rules.computers.includes(selected))
            selected = rules.computers[0] || ""
        current = selected ? rules.rule(selected) : {}
    }

    function change(field, value) {
        feedback = ""
        const next = Object.assign({}, current)
        next[field] = value
        const saved = rules.save(selected, next)
        refresh()
        return saved
    }

    Component.onCompleted: refresh()

    Connections {
        target: page.rules
        function onChanged() {
            page.refresh()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: page.narrow ? 8 : 16
        DfText {
            Layout.fillWidth: true
            text: qsTr("共享剪贴板")
            font.pixelSize: page.narrow ? 20 : 25
            font.bold: true
        }
        DfButton {
            objectName: "pauseClipboard"
            visible: page.rules.enabled && !!page.selected
            glyph: page.width < 350 ? "" : "clock"
            compact: page.narrow
            text: page.rules.paused ? qsTr("恢复共享") : qsTr("暂停 10 分钟")
            onClicked: page.rules.pause(!page.rules.paused)
        }
        DfSwitch {
            objectName: "clipboardEnabled"
            Accessible.name: qsTr("共享剪贴板总开关")
            checked: page.rules.enabled
            onClicked: page.rules.enabled = checked
        }
    }

    DfText {
        Layout.fillWidth: true
        visible: !!text
        color: Theme.red
        wrapMode: Text.Wrap
        text: page.rules.error
    }

    DfText {
        visible: !page.selected
        Layout.fillWidth: true
        Layout.topMargin: 76
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: Theme.muted
        text: qsTr("先在本机的屏幕排列中添加电脑，再为每台电脑设置共享方向和内容。")
    }
    DfButton {
        visible: !page.selected
        Layout.alignment: Qt.AlignHCenter
        text: qsTr("发现设备")
        kind: "primary"
        onClicked: page.addDevice()
    }

    GridLayout {
        Layout.fillWidth: true
        visible: !!page.selected
        columns: Math.min(Math.max(1, Math.floor(page.width / 175)), Math.max(1, page.rules.computers.length))
        columnSpacing: 10
        rowSpacing: 10
        Repeater {
            model: page.rules.computers
            DfButton {
                id: computer
                required property string modelData
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.preferredHeight: 66
                objectName: "clipboardPeer_" + modelData
                selected: page.selected === modelData
                Accessible.name: modelData
                onClicked: {
                    page.selected = modelData
                    page.refresh()
                }
                contentItem: RowLayout {
                    spacing: 12
                    DeviceArt { Layout.preferredWidth: 53; model: "monitor" }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        DfText {
                            Layout.fillWidth: true
                            text: computer.modelData
                            color: computer.foreground
                            font.weight: Font.DemiBold
                        }
                        DfText {
                            Layout.fillWidth: true
                            text: page.backend.clients.includes(computer.modelData) ? qsTr("已连接") : qsTr("已离线")
                            font.pixelSize: 12
                            color: Theme.muted
                        }
                    }
                }
            }
        }
    }

    GridLayout {
        Layout.fillWidth: true
        visible: !!page.selected
        columns: page.narrow ? 1 : 2
        rowSpacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            DfText { text: qsTr("共享方向"); font.weight: Font.DemiBold }
            DfText {
                Layout.fillWidth: true
                color: Theme.muted
                font.pixelSize: 13
                wrapMode: Text.Wrap
                text: !page.rules.enabled ? qsTr("共享总开关已关闭") : page.rules.paused ? qsTr("已暂停与所有电脑的共享")
                    : page.directions.find(item => item[0] === page.current.direction)?.[2] || ""
            }
        }
        RowLayout {
            spacing: 4
            Repeater {
                model: page.directions
                DfButton {
                    required property var modelData
                    objectName: "clipboardDirection_" + modelData[0]
                    compact: page.narrow
                    text: modelData[1]
                    selected: modelData[0] === page.current.direction
                    onClicked: page.change("direction", modelData[0])
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.columnSpan: page.narrow ? 1 : 2
            implicitHeight: 1
            color: Theme.rule
        }

        ColumnLayout {
            Layout.fillWidth: true
            DfText { text: qsTr("允许的内容"); font.weight: Font.DemiBold }
            DfText {
                Layout.fillWidth: true
                text: page.current.text || page.current.html || page.current.image
                    ? qsTr("仅分发已勾选的类型") : qsTr("未选择类型，所有内容都会被拦截")
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: Theme.muted
            }
        }

        RowLayout {
            spacing: 4
            Repeater {
                model: [["text", qsTr("纯文本")], ["html", qsTr("富文本")], ["image", qsTr("图片")]]
                DfButton {
                    required property var modelData
                    objectName: "clipboardType_" + modelData[0]
                    compact: true
                    selected: !!page.current[modelData[0]]
                    text: modelData[1]
                    glyph: selected ? "check" : ""
                    Accessible.checkable: true
                    Accessible.checked: selected
                    onClicked: page.change(modelData[0], !selected)
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: !!page.selected
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            DfText { text: qsTr("排除应用"); font.weight: Font.DemiBold }
            DfText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: Theme.muted
                text: page.rules.sourceSupported
                    ? qsTr("按 Windows 剪贴板所有者进程名判断。设置排除后，来源不明及来自其他电脑的内容均会拦截。")
                    : page.excluded.length
                        ? qsTr("此系统无法核实复制来源。已按排除规则拦截与此设备的剪贴板共享。")
                        : qsTr("此系统无法可靠识别复制来源。复制敏感信息前可暂停共享。")
            }
        }
        DfButton {
            objectName: "excludedApps"
            visible: page.rules.sourceSupported || page.excluded.length > 0
            glyph: "shield"
            compact: page.narrow
            text: page.excluded.length ? qsTr("已排除 %1 项").arg(page.excluded.length) : qsTr("设置")
            onClicked: {
                exclusions.target = page.selected
                exclusions.warning = ""
                apps.text = page.excluded.join(", ")
                exclusions.open()
            }
        }
    }

    DfSheet {
        id: exclusions
        implicitWidth: 432
        property string target
        property string warning
        contentItem: ColumnLayout {
            spacing: 14
            DfText {
                Layout.fillWidth: true
                font.pixelSize: 20
                font.weight: Font.DemiBold
                text: qsTr("排除应用")
            }
            DfText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.muted
                text: page.rules.sourceSupported
                    ? qsTr("输入进程文件名，用逗号分隔，最多 32 项。仅匹配系统报告的剪贴板所有者，无法追溯中转应用。清空后取消排除。")
                    : qsTr("此设备上的排除规则会拦截所有未知来源内容。移除后将恢复其他规则允许的共享。")
            }
            DfField {
                id: apps
                objectName: "excludedAppsField"
                Layout.fillWidth: true
                readOnly: !page.rules.sourceSupported
                placeholderText: "example.exe, editor.exe"
                Accessible.name: qsTr("进程文件名")
                onTextEdited: exclusions.warning = ""
            }
            DfText {
                Layout.fillWidth: true
                visible: !!text
                wrapMode: Text.Wrap
                text: exclusions.warning
                color: Theme.red
            }
            RowLayout {
                DfButton {
                    Layout.fillWidth: true
                    text: qsTr("取消")
                    onClicked: exclusions.close()
                }
                DfButton {
                    Layout.fillWidth: true
                    objectName: "saveExclusions"
                    enabled: exclusions.target === page.selected
                    text: page.rules.sourceSupported ? qsTr("保存") : qsTr("移除排除项")
                    kind: page.rules.sourceSupported ? "primary" : "danger"
                    onClicked: {
                        const entries = page.rules.sourceSupported
                            ? apps.text.split(/[,，]/).map(item => item.trim()).filter(item => !!item) : []
                        if (page.change("excluded", entries))
                            exclusions.close()
                        else
                            exclusions.warning = page.rules.error
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !!page.selected
        spacing: 8
        DfText { text: qsTr("向这台电脑发送"); font.weight: Font.DemiBold }
        RowLayout {
            DfButton {
                text: qsTr("自动同步")
                selected: !page.current.manual
                onClicked: page.change("manual", false)
            }
            DfButton {
                text: qsTr("手动发送")
                selected: !!page.current.manual
                onClicked: page.change("manual", true)
            }
        }
        DfText {
            Layout.fillWidth: true
            font.pixelSize: 13
            color: Theme.muted
            wrapMode: Text.Wrap
            text: page.current.manual
                ? qsTr("点击后读取所选格式，通过加密投送发送给在线的已配对设备，需对方接收。图片保存为 PNG，富文本保存为 HTML 源码文本文件，不会自动粘贴。")
                : qsTr("共享键鼠时自动同步符合规则的内容。")
        }
        RowLayout {
            visible: !!page.current.manual
            spacing: 6
            Repeater {
                model: [["text", qsTr("发送文本")], ["html", qsTr("发送源码")], ["image", qsTr("发送图片")]]
                DfButton {
                    required property var modelData
                    objectName: "manualClipboard_" + modelData[0]
                    enabled: page.canSend && !!page.current[modelData[0]]
                    text: modelData[1]
                    compact: page.narrow
                    glyph: page.narrow ? "" : "send"
                    kind: "subtle"
                    onClicked: {
                        if (page.backend.sendClipboard(page.selected, modelData[0]))
                            page.sending()
                        else
                            page.feedback = page.rules.error ? "" : page.backend.error
                    }
                }
            }
        }
        DfText {
            Layout.fillWidth: true
            visible: !!text
            text: page.feedback
            color: Theme.red
            wrapMode: Text.Wrap
        }
    }
    Rectangle {
        Layout.fillWidth: true
        visible: !!page.selected
        implicitHeight: note.implicitHeight + 30
        color: Theme.tint
        radius: 14
        DfText {
            id: note
            anchors.centerIn: parent
            width: parent.width - 34
            wrapMode: Text.Wrap
            color: Theme.muted
            lineHeight: 1.35
            font.pixelSize: 13
            text: qsTr("由共享键鼠的电脑执行规则，发送和接收以该电脑为准。旧版客户端可能先上传内容，再由主机按类型过滤。暂停或修改规则会重启主机共享，连接会短暂中断。")
        }
    }
}
