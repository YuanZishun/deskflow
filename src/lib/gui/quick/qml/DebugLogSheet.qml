// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

DfSheet {
    id: panel

    required property var log
    readonly property var entries: visible && log ? log.entries : []
    readonly property var categories: ["", "system", "discovery", "pairing", "core", "ipc", "transfer"]
    readonly property var labels: [qsTr("全部模块"), qsTr("系统"), qsTr("设备发现"), qsTr("配对"),
                                   qsTr("键鼠核心"), qsTr("进程通信"), qsTr("文件投送")]
    readonly property string category: categories[categoryPicker.currentIndex] || ""
    readonly property bool narrow: availableWidth < 520
    property bool problemsOnly: false
    property bool following: true
    property string notice: ""
    property bool copyFailed: false

    objectName: "debugLogSheet"
    width: Math.min(parent.width - 24, 880)
    height: Math.min(parent.height - 32, 640)
    padding: width < 480 ? 15 : 24
    closePolicy: Popup.CloseOnEscape

    function notify(message, failed) {
        notice = message
        copyFailed = failed
        noticeTimer.restart()
    }

    function showLatest() {
        if (visible && following && rows.count)
            list.positionViewAtEnd()
    }

    // Replacing the whole ListView model for each event resets the user's
    // scroll position. Keep the overlapping rows as the bounded log rolls.
    function matches(row, event) {
        return row.time === event.time && row.level === event.level
            && row.category === event.category && row.message === event.message
    }

    function refresh() {
        if (!visible || !log)
            return
        const filtered = []
        for (const entry of entries) {
            if (category && entry.category !== category)
                continue
            if (problemsOnly && entry.level !== "warning" && entry.level !== "error")
                continue
            filtered.push(entry)
        }

        let discarded = 0
        while (discarded < rows.count && (!filtered.length || !matches(rows.get(discarded), filtered[0])))
            ++discarded
        if (discarded)
            rows.remove(0, discarded)
        let kept = 0
        while (kept < rows.count && kept < filtered.length && matches(rows.get(kept), filtered[kept]))
            ++kept
        if (kept < rows.count)
            rows.remove(kept, rows.count - kept)
        for (let i = kept; i < filtered.length; ++i)
            rows.append(filtered[i])
        Qt.callLater(showLatest)
    }

    function updateFilter() {
        notice = ""
        rows.clear()
        refresh()
    }

    onEntriesChanged: Qt.callLater(refresh)
    onCategoryChanged: updateFilter()
    onProblemsOnlyChanged: updateFilter()
    onFollowingChanged: showLatest()
    onOpened: {
        following = true
        refresh()
        list.forceActiveFocus()
    }
    onClosed: {
        rows.clear()
        notice = ""
    }

    Timer { id: noticeTimer; interval: 3200; onTriggered: panel.notice = "" }
    ListModel { id: rows }

    contentItem: ColumnLayout {
        spacing: panel.narrow ? 10 : 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            DfText {
                text: qsTr("调试日志")
                font.pixelSize: panel.narrow ? 20 : 23
                font.bold: true
            }
            DfText {
                Layout.fillWidth: true
                color: Theme.muted
                font.pixelSize: 12
                text: qsTr("%1 / %2 条").arg(rows.count).arg(panel.entries.length)
            }
            DfText {
                visible: !panel.narrow
                color: Theme.faint
                font.pixelSize: 12
                text: Qt.platform.os === "osx" ? "⌘⇧L" : "Ctrl + Shift + L"
            }
            DfButton {
                objectName: "closeDebugLog"
                kind: "link"
                glyph: "x"
                Accessible.name: qsTr("关闭调试日志")
                onClicked: panel.close()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: panel.narrow ? 6 : 10
            ComboBox {
                id: categoryPicker
                objectName: "debugCategory"
                Accessible.name: qsTr("筛选模块")
                Layout.fillWidth: panel.narrow
                Layout.preferredWidth: 144
                Layout.minimumWidth: 92
                model: panel.labels
                currentIndex: 0
                implicitHeight: 36
                font.pixelSize: 13
                palette.buttonText: Theme.ink
                palette.text: Theme.ink
                palette.window: Theme.surface
                palette.base: Theme.surface
                palette.highlight: Theme.active
                palette.highlightedText: Theme.blue
                indicator: DfText {
                    x: categoryPicker.width - width - 9
                    anchors.verticalCenter: parent.verticalCenter
                    text: "⌄"
                }
                contentItem: DfText {
                    leftPadding: 7
                    text: categoryPicker.displayText
                    font.pixelSize: 13
                }
                background: Rectangle {
                    radius: 9
                    color: Theme.surface
                    border.color: categoryPicker.activeFocus ? Theme.blue : Theme.edge
                }
            }
            DfButton {
                objectName: "debugProblems"
                compact: panel.narrow
                selected: panel.problemsOnly
                glyph: panel.problemsOnly && !panel.narrow ? "check" : ""
                text: qsTr("仅警告和错误")
                Accessible.checkable: true
                Accessible.checked: selected
                onClicked: panel.problemsOnly = !panel.problemsOnly
            }
            Item { Layout.fillWidth: true; visible: !panel.narrow }
            DfButton {
                objectName: "debugFollow"
                text: panel.following ? qsTr("暂停跟随") : qsTr("恢复跟随")
                kind: panel.following ? "normal" : "subtle"
                compact: panel.narrow
                onClicked: panel.following = !panel.following
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.rail
            border.color: Theme.edge
            radius: 12

            ListView {
                id: list
                objectName: "debugEntries"
                anchors.fill: parent
                anchors.margins: 7
                model: rows
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                activeFocusOnTab: true
                Accessible.name: qsTr("调试日志列表")
                onMovementStarted: panel.following = false
                onWidthChanged: Qt.callLater(panel.showLatest)
                onHeightChanged: Qt.callLater(panel.showLatest)
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_End) {
                        panel.following = true
                        panel.showLatest()
                        event.accepted = true
                    } else if (event.key === Qt.Key_Home) {
                        panel.following = false
                        list.positionViewAtBeginning()
                        event.accepted = true
                    }
                }
                ScrollBar.vertical: ScrollBar {
                    onPressedChanged: if (pressed) panel.following = false
                }

                delegate: Column {
                    id: row
                    required property string time
                    required property string level
                    required property string category
                    required property string message

                    readonly property color severity: level === "error" ? Theme.red
                        : level === "warning" ? (Theme.dark ? "#ffce78" : "#965600") : Theme.blue
                    width: list.width - 12
                    spacing: 0
                    GridLayout {
                        x: 6
                        width: parent.width - 12
                        columns: panel.narrow ? 3 : 4
                        columnSpacing: 10
                        rowSpacing: 5
                        DfText {
                            Layout.topMargin: 9
                            Layout.bottomMargin: panel.narrow ? 0 : 9
                            Layout.alignment: Qt.AlignTop
                            text: row.time
                            font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"
                            color: Theme.muted
                            font.pixelSize: 12
                            lineHeight: 20
                            lineHeightMode: Text.FixedHeight
                        }
                        Rectangle {
                            Layout.topMargin: 9
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: 44
                            implicitHeight: 20
                            radius: 6
                            color: Qt.alpha(row.severity, Theme.dark ? 0.15 : 0.09)
                            DfText {
                                anchors.centerIn: parent
                                color: row.severity
                                text: row.level === "error" ? qsTr("错误") : row.level === "warning" ? qsTr("警告") : qsTr("信息")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }
                        DfText {
                            Layout.topMargin: 9
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: 60
                            Layout.fillWidth: panel.narrow
                            text: panel.labels[panel.categories.indexOf(row.category)] || row.category
                            color: Theme.muted
                            font.pixelSize: 13
                            lineHeight: 20
                            lineHeightMode: Text.FixedHeight
                        }
                        DfText {
                            Layout.fillWidth: true
                            Layout.columnSpan: panel.narrow ? 3 : 1
                            Layout.topMargin: panel.narrow ? 0 : 9
                            Layout.bottomMargin: 9
                            text: row.message
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            lineHeight: 20
                            lineHeightMode: Text.FixedHeight
                        }
                    }
                    Rectangle { width: parent.width; height: 1; color: Theme.edge }
                }
            }

            DfText {
                objectName: "debugEmpty"
                visible: !rows.count
                anchors.centerIn: parent
                width: parent.width - 36
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.muted
                text: panel.entries.length ? qsTr("没有符合筛选条件的日志。") : qsTr("暂无调试日志。新事件会显示在这里。")
            }
        }

        DfText {
            Layout.fillWidth: true
            text: qsTr("保留最近 %1 条脱敏日志。复制时附带系统与版本信息。分享前请复核内容，开启剪贴板共享时可能同步到其他电脑。")
                .arg(panel.log?.capacity || 0)
            color: Theme.muted
            font.pixelSize: 12
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }

        GridLayout {
            Layout.fillWidth: true
            columns: panel.narrow ? 2 : 3
            columnSpacing: 10
            DfText {
                objectName: "debugNotice"
                Layout.fillWidth: true
                Layout.columnSpan: panel.narrow ? 2 : 1
                visible: !panel.narrow || !!text
                text: panel.notice
                color: panel.copyFailed ? Theme.red : Theme.green
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            DfButton {
                objectName: "debugClear"
                Layout.fillWidth: panel.narrow
                text: qsTr("清空全部")
                kind: "danger"
                compact: panel.narrow
                enabled: !!panel.entries.length
                onClicked: {
                    panel.log.clear()
                    panel.notify(qsTr("已清空调试日志，连接记录保留。"), false)
                }
            }
            DfButton {
                objectName: "debugCopy"
                Layout.fillWidth: panel.narrow
                text: qsTr("复制筛选结果")
                glyph: "copy"
                kind: "primary"
                compact: panel.narrow
                enabled: !!rows.count
                onClicked: {
                    const copied = panel.log.copy(panel.category, panel.problemsOnly)
                    panel.notify(copied ? qsTr("已复制筛选后的脱敏日志。") : qsTr("复制失败，请检查剪贴板权限。"), !copied)
                }
            }
        }
    }
}
