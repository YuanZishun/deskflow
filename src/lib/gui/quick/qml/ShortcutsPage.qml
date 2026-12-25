// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page

    required property var backend
    signal addDevice()
    readonly property var shortcuts: backend.shortcuts
    readonly property bool compact: width < 520
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property bool canRun: !!backend.running && !!backend.server && !!backend.connected && !!backend.canSwitchControl
    readonly property bool available: !shortcuts.readOnlyReason && shortcuts.devices.length > 0
    readonly property var actions: ["switch", "next", "back", "refresh", "play", "mute"]
    readonly property var labels: [qsTr("切换控制"), qsTr("下一页"), qsTr("上一页"), qsTr("刷新 · F5"),
                                    qsTr("空格 · 播放或暂停"), qsTr("静音")]
    readonly property var modifiers: ["Control", "Alt", "Shift", "Super"]
    readonly property var destinations: ["super", "ctrl", "alt", "shift", "meta", "altgr", "none"]
    readonly property var destinationLabels: ["Super", "Ctrl", "Alt", "Shift", "Meta", "AltGr", qsTr("禁用")]
    readonly property var nativeKeys: ["super", "ctrl", "alt"]
    readonly property var adaptedKeys: ["ctrl", "super", "alt"]
    property string target: ""
    property var stored: []
    property var draft: []
    property bool custom: false
    property string feedback: ""
    property string trialNotice: ""
    Timer { id: trialTimer; interval: 1800; onTriggered: page.trialNotice = "" }
    spacing: 15

    function keyLabel(key) {
        if (key === "Control") return "Ctrl"
        if (key === "Alt" && mac) return "Cmd"
        if (key === "Super" && mac) return "Option"
        return key.length === 1 ? key.toUpperCase() : key
    }

    function loadMapping(name) {
        target = shortcuts.devices.includes(name) ? name : shortcuts.devices[0] || ""
        stored = target ? shortcuts.mapping(target) : []
        draft = stored.slice()
        custom = draft.join() !== nativeKeys.join() && draft.join() !== adaptedKeys.join()
        feedback = ""
    }

    Component.onCompleted: loadMapping("")
    Connections {
        target: page.shortcuts
        function onChanged() {
            page.loadMapping(page.target)
        }
    }

    component Picker: ComboBox {
        id: selection
        implicitHeight: 36
        Layout.minimumWidth: 70
        font.pixelSize: 13
        palette.text: Theme.ink
        palette.buttonText: Theme.ink
        palette.window: Theme.surface
        palette.base: Theme.surface
        palette.highlight: Theme.active
        palette.highlightedText: Theme.blue
        background: Rectangle {
            radius: 8
            color: Theme.surface
            border.color: selection.activeFocus ? Theme.blue : Theme.edge
        }
        indicator: DfText {
            anchors.verticalCenter: parent.verticalCenter
            x: selection.width - width - 10
            text: "⌄"
        }
        contentItem: DfText {
            leftPadding: 10
            font.pixelSize: 13
            text: selection.displayText
        }
    }

    component Keycaps: Row {
        id: caps
        required property string combo
        spacing: 4
        Repeater {
            model: caps.combo.split("+")
            delegate: Rectangle {
                required property string modelData
                implicitWidth: Math.max(27, label.implicitWidth + 12)
                implicitHeight: 27
                color: Theme.soft
                border.color: Theme.edge
                radius: 6
                DfText {
                    id: label
                    anchors.centerIn: parent
                    text: page.keyLabel(parent.modelData)
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        DfText {
            Layout.fillWidth: true
            text: qsTr("快捷操作")
            font.pixelSize: page.compact ? 21 : 25
            font.weight: Font.DemiBold
        }
        DfButton {
            objectName: "newShortcut"
            enabled: page.available
            glyph: "plus"
            text: qsTr("添加快捷键")
            onClicked: editor.edit(-1)
        }
    }
    DfText {
        Layout.fillWidth: true
        Layout.topMargin: page.available ? 0 : 80
        horizontalAlignment: page.available ? Text.AlignLeft : Text.AlignHCenter
        color: Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        lineHeight: 1.3
        text: page.shortcuts.readOnlyReason || (!page.available
            ? qsTr("用本机共享键鼠并登记其他电脑后，可配置跨设备快捷键和键位映射。")
            : qsTr("使用本机键鼠时生效。只有切换控制会移动焦点，其他操作直接发给目标电脑。")
              + (page.backend.running && page.backend.server ? qsTr(" 保存时将重启共享。") : ""))
    }
    DfText {
        Layout.fillWidth: true
        visible: page.available && page.shortcuts.rows.length > 0
        text: page.backend.error || page.trialNotice || (page.canRun
            ? qsTr("试用会立即在在线目标上执行该操作。")
            : qsTr("试用需要在提供键鼠的电脑上运行新版桌面进程，并连接目标电脑。"))
        wrapMode: Text.Wrap
        color: page.backend.error ? Theme.red : Theme.muted
        font.pixelSize: 13
    }
    DfButton {
        Layout.alignment: Qt.AlignHCenter
        visible: !page.available && !page.shortcuts.readOnlyReason
        text: qsTr("发现设备")
        kind: "primary"
        onClicked: page.addDevice()
    }
    DfText {
        visible: page.available && page.shortcuts.rows.length === 0
        Layout.topMargin: 12
        Layout.bottomMargin: 14
        text: qsTr("还没有快捷键，添加一个试试。")
        color: Theme.muted
        font.pixelSize: 13
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: page.available && page.shortcuts.rows.length > 0
        spacing: 0
        Repeater {
            model: page.shortcuts.rows
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool editable: !!modelData.action
                readonly property bool online: page.canRun && (modelData.target === page.backend.localName
                    || page.backend.clients.includes(modelData.target))
                readonly property string label: !editable ? qsTr("经典界面快捷键")
                    : modelData.action === "switch" && modelData.target === page.backend.localName
                      ? qsTr("返回本机") : page.labels[page.actions.indexOf(modelData.action)]
                Layout.fillWidth: true
                implicitHeight: page.compact ? 84 : 68
                DfText {
                    anchors.left: parent.left
                    anchors.right: page.compact ? tryButton.left : keys.left
                    anchors.rightMargin: 12
                    y: page.compact ? 9 : 13
                    font.weight: Font.DemiBold
                    text: row.label + (page.compact && row.editable ? "  ·  " + row.modelData.target : "")
                }
                DfText {
                    visible: !page.compact
                    anchors.left: parent.left
                    anchors.right: keys.left
                    anchors.rightMargin: 12
                    y: 37
                    font.pixelSize: 12
                    color: Theme.muted
                    text: row.editable ? row.modelData.target + (page.canRun && !row.online ? qsTr(" · 离线") : "")
                                       : qsTr("保留现有操作，请在经典界面编辑")
                }
                Item {
                    id: keys
                    x: page.compact ? 0 : row.width * 0.4
                    width: tryButton.x - x - 8
                    height: 30
                    y: page.compact ? 40 : 20
                    clip: true
                    Keycaps {
                        anchors.verticalCenter: parent.verticalCenter
                        combo: row.modelData.combo
                        transformOrigin: Item.Left
                        scale: Math.min(1, keys.width / Math.max(1, implicitWidth))
                    }
                }
                DfButton {
                    id: tryButton
                    anchors.right: editButton.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "tryShortcut" + row.index
                    enabled: row.editable && row.online && page.backend.canTryShortcut(row.index)
                             && (row.modelData.action !== "switch" || row.modelData.target !== page.backend.controlTarget)
                    visible: row.editable
                    text: qsTr("试用")
                    kind: "subtle"
                    compact: page.compact
                    Accessible.name: qsTr("试用 %1 · %2").arg(row.label).arg(row.modelData.target || "")
                    onClicked: {
                        if (page.backend.tryShortcut(row.index)) {
                            page.trialNotice = qsTr("已向 %1 请求试用「%2」。").arg(row.modelData.target).arg(row.label)
                            trialTimer.restart()
                        }
                    }
                }
                DfButton {
                    id: editButton
                    objectName: "editShortcut" + row.index
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: row.editable
                    kind: "link"
                    text: row.editable ? qsTr("编辑") : qsTr("只读")
                    onClicked: editor.edit(row.index)
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.rule
                }
            }
        }
    }
    RowLayout {
        visible: page.available
        Layout.fillWidth: true
        Layout.topMargin: 9
        DfText {
            Layout.fillWidth: true
            text: qsTr("键位映射")
            font.pixelSize: 17
            font.weight: Font.DemiBold
        }
        Picker {
            objectName: "mappingTarget"
            Layout.preferredWidth: Math.min(186, page.width * 0.5)
            model: page.shortcuts.devices
            currentIndex: page.shortcuts.devices.indexOf(page.target)
            Accessible.name: qsTr("键位映射目标设备")
            onActivated: index => page.loadMapping(page.shortcuts.devices[index])
        }
    }
    Rectangle {
        visible: page.available
        Layout.fillWidth: true
        implicitHeight: mappings.implicitHeight + 30
        radius: 14
        color: Theme.rail

        ColumnLayout {
            id: mappings
            x: 15
            y: 15
            width: parent.width - 30
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 5
                DfText {
                    visible: !page.compact
                    Layout.fillWidth: true
                    text: qsTr("使用本机键盘")
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: [page.mac ? "⌘ → Ctrl" : "Super → Ctrl", qsTr("原生"), qsTr("自定义")]
                    delegate: DfButton {
                        required property int index
                        required property string modelData
                        objectName: "mappingPreset" + index
                        Layout.fillWidth: page.compact
                        text: modelData
                        compact: page.compact
                        kind: "normal"
                        selected: page.custom ? index === 2 : index === (page.draft.join() === page.nativeKeys.join() ? 1 : 0)
                        onClicked: {
                            page.custom = index === 2
                            if (!page.custom)
                                page.draft = index === 0 ? page.adaptedKeys : page.nativeKeys
                        }
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.edge }
            GridLayout {
                Layout.fillWidth: true
                columns: page.compact ? 1 : 3
                columnSpacing: 12
                Repeater {
                    model: [page.mac ? "⌘ Cmd" : "Super", "Ctrl", page.mac ? "Option" : "Alt"]
                    delegate: RowLayout {
                        id: mapping
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        spacing: 7
                        DfText {
                            text: mapping.modelData + "  →"
                            color: Theme.muted
                            font.pixelSize: 13
                        }
                        Picker {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 80
                            visible: page.custom
                            model: page.destinationLabels
                            Accessible.name: mapping.modelData
                            currentIndex: page.destinations.indexOf(page.draft[mapping.index])
                            onActivated: index => {
                                const next = page.draft.slice()
                                next[mapping.index] = page.destinations[index]
                                page.draft = next
                            }
                        }
                        DfText {
                            Layout.fillWidth: true
                            visible: !page.custom
                            color: Theme.blue
                            font.weight: Font.Medium
                            text: page.destinationLabels[page.destinations.indexOf(page.draft[mapping.index])] || ""
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                DfText {
                    Layout.fillWidth: true
                    text: page.feedback || qsTr("Super 对应 Mac 的 ⌘ 和 Windows 的 Win 键。")
                    color: page.feedback ? Theme.red : Theme.muted
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
                DfButton {
                    objectName: "saveMapping"
                    enabled: page.draft.join() !== page.stored.join()
                    text: qsTr("保存映射")
                    kind: "primary"
                    onClicked: {
                        if (!page.shortcuts.setMapping(page.target, page.draft))
                            page.feedback = page.shortcuts.error
                    }
                }
            }
        }
    }
    DfSheet {
        id: editor
        property int row: -1
        property string action: "switch"
        property string target: ""
        property string base: ""
        property var modifiers: []
        property string warning: ""
        readonly property var targets: action === "switch" ? [page.backend.localName].concat(Array.from(page.shortcuts.devices))
                                                           : page.shortcuts.devices
        readonly property string combo: modifiers.concat([base]).join("+")

        function assign(combo) {
            const parts = combo.split("+")
            base = parts.pop()
            modifiers = parts
            warning = ""
        }

        function edit(index) {
            row = index
            const item = page.shortcuts.rows[index]
            action = item?.action || "switch"
            target = item?.target || page.target
            assign(item?.combo || "Control+Shift+1")
            open()
            capture.forceActiveFocus()
        }

        contentItem: ColumnLayout {
            spacing: 13
            DfText {
                Layout.alignment: Qt.AlignHCenter
                text: editor.row < 0 ? qsTr("添加快捷键") : qsTr("编辑快捷键")
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 15
                rowSpacing: 10
                DfText { text: qsTr("操作") }
                Picker {
                    objectName: "keyAction"
                    Layout.fillWidth: true
                    model: page.labels
                    currentIndex: page.actions.indexOf(editor.action)
                    Accessible.name: qsTr("操作")
                    onActivated: index => {
                        editor.action = page.actions[index]
                        if (!editor.targets.includes(editor.target))
                            editor.target = page.target
                    }
                }
                DfText { text: qsTr("目标电脑") }
                Picker {
                    objectName: "keyTarget"
                    Layout.fillWidth: true
                    model: editor.targets
                    currentIndex: editor.targets.indexOf(editor.target)
                    Accessible.name: qsTr("目标电脑")
                    onActivated: index => editor.target = editor.targets[index]
                }
            }
            Rectangle {
                id: capture
                objectName: "shortcutCapture"
                Layout.fillWidth: true
                implicitHeight: 62
                radius: 11
                color: Theme.rail
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? Theme.blue : Theme.edge
                activeFocusOnTab: true
                Accessible.name: qsTr("按下新的快捷键")
                Keycaps { anchors.centerIn: parent; combo: editor.combo }
                TapHandler { onTapped: capture.forceActiveFocus() }
                Keys.onShortcutOverride: event => {
                    if (event.key !== Qt.Key_Escape && event.key !== Qt.Key_Tab)
                        event.accepted = true
                }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Escape || event.key === Qt.Key_Tab)
                        return
                    event.accepted = true
                    if (event.isAutoRepeat)
                        return
                    const value = page.shortcuts.capture(event.key, event.modifiers)
                    if (value)
                        editor.assign(value)
                    else if (![Qt.Key_Control, Qt.Key_Meta, Qt.Key_Alt, Qt.Key_Shift].includes(event.key))
                        editor.warning = qsTr("请选择一至三个修饰键和一个主键。")
                }
            }
            DfText {
                Layout.fillWidth: true
                font.pixelSize: 12
                color: Theme.muted
                wrapMode: Text.Wrap
                text: qsTr("在上方按下组合键，或用下方控件选择。")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: page.modifiers
                    DfButton {
                        required property string modelData
                        text: page.keyLabel(modelData)
                        compact: true
                        selected: editor.modifiers.includes(modelData)
                        onClicked: {
                            editor.modifiers = selected ? editor.modifiers.filter(k => k !== modelData)
                                                        : editor.modifiers.concat([modelData])
                            editor.warning = ""
                        }
                    }
                }
                Picker {
                    Layout.fillWidth: true
                    model: page.shortcuts.bases
                    currentIndex: page.shortcuts.bases.indexOf(editor.base)
                    Accessible.name: qsTr("主键")
                    onActivated: index => editor.base = page.shortcuts.bases[index]
                }
            }
            DfText {
                Layout.fillWidth: true
                visible: !!editor.warning
                text: editor.warning
                color: Theme.red
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                DfButton {
                    objectName: "removeShortcut"
                    visible: editor.row >= 0
                    kind: "danger"
                    text: qsTr("删除")
                    onClicked: {
                        if (page.shortcuts.removeShortcut(editor.row))
                            editor.close()
                        else
                            editor.warning = page.shortcuts.error
                    }
                }
                DfButton {
                    Layout.fillWidth: true
                    text: qsTr("取消")
                    onClicked: editor.close()
                }
                DfButton {
                    objectName: "saveShortcut"
                    Layout.fillWidth: true
                    text: qsTr("保存")
                    kind: "primary"
                    onClicked: {
                        if (page.shortcuts.saveShortcut(editor.row, editor.combo, editor.action, editor.target))
                            editor.close()
                        else
                            editor.warning = page.shortcuts.error
                    }
                }
            }
        }
    }
}
