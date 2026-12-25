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

    readonly property var screens: backend.layout
    readonly property var names: screens.directions.filter(name => name !== "")
    readonly property bool split: screens.top !== ""
    readonly property bool two: screens.bottom !== ""
    readonly property bool compact: width < 520
    readonly property bool editable: screens.readOnlyReason === "" && names.length > 0 && (!backend.running || backend.server)
    readonly property var labels: [qsTr("右侧"), qsTr("左侧"), qsTr("上方"), qsTr("下方")]
    readonly property color teal: Theme.dark ? "#56d5c4" : "#008574"
    property string error: ""
    property int choice: -1
    property int draft: -1
    property int position: 32
    readonly property int cut: draft < 0 ? screens.percent : draft
    readonly property int first: two ? 0 : cut
    readonly property int last: two ? cut : 100 - cut
    readonly property bool upper: position >= first && position < last
    readonly property bool crossing: upper || two
    readonly property real landing: upper ? (position - first) / (last - first)
                                         : two ? (position - last) / (100 - last) : 0
    readonly property color routeColor: upper ? Theme.blue : two ? teal : Theme.muted
    spacing: 15

    function saved(ok) {
        error = ok ? "" : qsTr("未能保存，请检查当前排列和配置文件权限。")
        choice = -1
        draft = -1
    }

    function applyEdge(top, bottom, percent) {
        saved(screens.setEdge(top, bottom, percent))
    }

    function choose(index) {
        if (choice >= 0 && choice !== index && screens.directions[choice])
            saved(screens.moveScreen(choice, index))
        else
            choice = screens.directions[index] && choice !== index ? index : -1
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        DfText {
            Layout.fillWidth: true
            text: qsTr("屏幕排列")
            font.pixelSize: page.compact ? 21 : 25
            font.weight: Font.DemiBold
        }
        DfButton {
            objectName: "identifyScreens"
            glyph: "identify"
            text: page.width < 355 ? "" : qsTr("识别屏幕")
            Accessible.name: qsTr("识别屏幕")
            compact: page.compact
            onClicked: page.backend.identify()
        }
        DfButton {
            glyph: "plus"
            text: qsTr("添加设备")
            compact: page.compact
            onClicked: page.addDevice()
        }
    }

    DfText {
        visible: !page.editable
        Layout.fillWidth: true
        Layout.topMargin: 82
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        color: Theme.muted
        text: page.screens.readOnlyReason || (page.backend.running && !page.backend.server
            ? qsTr("请在提供键鼠的电脑上调整屏幕排列。")
            : qsTr("当前排列中只有本机。用本机共享键鼠，登记其他电脑后即可调整位置。"))
    }
    DfButton {
        visible: !page.editable && !page.screens.readOnlyReason
        Layout.alignment: Qt.AlignHCenter
        text: qsTr("发现设备")
        kind: "primary"
        onClicked: page.addDevice()
    }

    RowLayout {
        visible: page.editable
        Layout.fillWidth: true
        Layout.topMargin: 8
        Rectangle {
            color: Theme.soft
            radius: 10
            implicitWidth: tabs.implicitWidth + 8
            implicitHeight: 39
            Row {
                id: tabs
                anchors.centerIn: parent
                spacing: 4
                Repeater {
                    model: [qsTr("四向排列"), qsTr("右侧分区")]
                    delegate: DfButton {
                        id: tab
                        required property int index
                        required property string modelData
                        objectName: index === 0 ? "gridMode" : "splitMode"
                        text: modelData
                        selected: page.split === (index === 1)
                        height: 31
                        background: Rectangle {
                            radius: 7
                            color: tab.selected || tab.hovered ? Theme.surface : "transparent"
                            border.width: tab.visualFocus ? 1 : 0
                            border.color: Theme.blue
                        }
                        onClicked: {
                            if (!selected) {
                                if (index === 0)
                                    page.applyEdge("", "", 0)
                                else
                                    page.applyEdge(page.names[0], page.names[1] || "", page.names.length > 1 ? 55 : 15)
                            }
                        }
                    }
                }
            }
        }
        DfText {
            Layout.fillWidth: true
            visible: !page.compact
            horizontalAlignment: Text.AlignRight
            color: Theme.muted
            font.pixelSize: 12
            text: page.backend.running && page.backend.server ? qsTr("自动保存 · 修改将重启共享") : qsTr("自动保存")
        }
    }
    DfText {
        visible: page.editable
        Layout.fillWidth: true
        color: page.error ? Theme.red : Theme.muted
        font.pixelSize: 13
        wrapMode: Text.Wrap
        text: page.error || (!page.split ? qsTr("拖动电脑，让屏幕位置与桌面一致。也可选中设备后点击方向。")
            : page.two ? qsTr("拖动分界线分配上下两段，在左侧屏幕上滑动预览落点。")
                       : qsTr("拖动滑块调整本机右边缘的跨屏范围，在左侧屏幕上滑动预览落点。"))
    }

    component Board: Rectangle {
        radius: 15
        color: Theme.rail
        border.color: Theme.edge
        Canvas {
            anchors.fill: parent
            anchors.margins: 8
            property color ink: Theme.faint
            opacity: 0.33
            onInkChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = ink
                for (let i = 8; i < width; i += 16)
                    for (let j = 8; j < height; j += 16)
                        ctx.fillRect(i, j, 1, 1)
            }
        }
    }

    Board {
        id: grid
        visible: page.editable && !page.split
        Layout.fillWidth: true
        implicitHeight: 3 * cellH + 48
        readonly property real inset: page.compact ? 10 : width * 0.08
        readonly property real cellW: (width - inset * 2 - 16) / 3
        readonly property real cellH: page.compact ? 86 : 112
        property int dropIndex: -1

        function target(point) {
            for (let i = 0; i < 4; ++i) {
                const cell = cells.itemAt(i)
                if (cell && cell.contains(cell.mapFromItem(grid, point)))
                    return i
            }
            return -1
        }

        Repeater {
            id: cells
            model: 5
            delegate: Item {
                id: cell
                required property int index
                readonly property bool local: index === 4
                readonly property string name: local ? page.backend.localName : page.screens.directions[index] || ""
                readonly property bool selected: page.choice === index || grid.dropIndex === index
                objectName: "layoutCell" + index
                x: grid.inset + [2, 0, 1, 1, 1][index] * (grid.cellW + 8)
                y: 16 + [1, 1, 0, 2, 1][index] * (grid.cellH + 8)
                width: grid.cellW
                height: grid.cellH
                z: drag.moving ? 2 : 1
                activeFocusOnTab: !local
                Accessible.role: Accessible.Button
                Accessible.name: local ? name : page.labels[index] + " " + name
                Accessible.onPressAction: if (!local) page.choose(index)
                Keys.onReturnPressed: if (!local) page.choose(index)
                Keys.onSpacePressed: if (!local) page.choose(index)

                Rectangle {
                    radius: 12
                    width: parent.width
                    height: parent.height
                    x: drag.moving ? drag.mouseX - drag.start.x : 0
                    y: drag.moving ? drag.mouseY - drag.start.y : 0
                    opacity: drag.moving ? 0.82 : 1
                    color: cell.local || cell.selected ? Theme.active
                        : cell.name ? Theme.surface : drag.containsMouse ? Theme.tint : "transparent"
                    border.color: cell.selected || cell.activeFocus ? Theme.blue : Theme.edge
                    border.width: cell.selected || cell.activeFocus ? 2 : 1
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 8
                        spacing: 6
                        DeviceArt {
                            visible: !!cell.name
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(page.compact ? 70 : 88, parent.width * 0.9)
                            model: cell.local ? "laptop" : "monitor"
                        }
                        DfText {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.local ? qsTr("本机") : cell.name || page.labels[cell.index]
                            color: cell.selected ? Theme.blue : cell.name ? Theme.ink : Theme.muted
                            font.pixelSize: 13
                            font.weight: cell.name ? Font.DemiBold : Font.Normal
                        }
                    }
                }
                MouseArea {
                    id: drag
                    anchors.fill: parent
                    enabled: !cell.local
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: moving ? Qt.ClosedHandCursor : cell.name ? Qt.OpenHandCursor : Qt.PointingHandCursor
                    property point start
                    property bool moving: false
                    onPressed: mouse => {
                        start = Qt.point(mouse.x, mouse.y)
                        cell.forceActiveFocus()
                    }
                    onPositionChanged: mouse => {
                        if (!pressed || !cell.name)
                            return
                        if (Math.hypot(mouse.x - start.x, mouse.y - start.y) > 8)
                            moving = true
                        if (moving)
                            grid.dropIndex = grid.target(mapToItem(grid, mouse.x, mouse.y))
                    }
                    onReleased: {
                        if (!moving && containsMouse)
                            page.choose(cell.index)
                        else if (moving && grid.dropIndex >= 0 && grid.dropIndex !== cell.index)
                            page.saved(page.screens.moveScreen(cell.index, grid.dropIndex))
                        moving = false
                        grid.dropIndex = -1
                    }
                    onCanceled: {
                        moving = false
                        grid.dropIndex = -1
                    }
                }
            }
        }
    }

    component Picker: RowLayout {
        id: picker
        required property bool isTop
        spacing: 7
        DfText {
            text: picker.isTop ? (page.two ? qsTr("上段") : qsTr("右侧")) : qsTr("下段")
            color: Theme.muted
            font.pixelSize: 13
        }
        ComboBox {
            id: selector
            objectName: picker.isTop ? "edgeUpper" : "edgeLower"
            Layout.fillWidth: true
            Layout.preferredWidth: 100
            Layout.minimumWidth: 55
            implicitHeight: 36
            model: page.names
            currentIndex: page.names.indexOf(picker.isTop ? page.screens.top : page.screens.bottom)
            font.pixelSize: 13
            palette.buttonText: Theme.ink
            palette.text: Theme.ink
            palette.window: Theme.surface
            palette.base: Theme.surface
            palette.highlight: Theme.active
            palette.highlightedText: Theme.blue
            indicator: DfText {
                anchors.verticalCenter: parent.verticalCenter
                x: selector.width - width - 9
                text: "⌄"
                font.pixelSize: 16
                color: Theme.ink
            }
            contentItem: DfText {
                text: selector.displayText
                leftPadding: 4
                font.pixelSize: 13
                color: Theme.ink
            }
            background: Rectangle {
                radius: 9
                color: Theme.surface
                border.color: parent.activeFocus ? Theme.blue : Theme.edge
            }
            onActivated: index => {
                const picked = page.names[index]
                const top = page.screens.top
                const bottom = page.screens.bottom
                if (picker.isTop)
                    page.applyEdge(picked, picked === bottom ? top : bottom, page.cut)
                else
                    page.applyEdge(picked === top ? bottom : top, picked, page.cut)
            }
        }
    }
    RowLayout {
        visible: page.editable && page.split
        Layout.fillWidth: true
        spacing: page.compact ? 6 : 15
        Picker { Layout.fillWidth: true; isTop: true }
        DfButton {
            visible: page.two
            glyph: "swap"
            kind: "link"
            Accessible.name: qsTr("交换上下设备")
            onClicked: page.applyEdge(page.screens.bottom, page.screens.top, page.cut)
        }
        Picker { Layout.fillWidth: true; isTop: false; visible: page.two }
        DfButton {
            visible: !page.two && page.names.length > 1
            text: qsTr("添加下段")
            kind: "link"
            onClicked: page.applyEdge(page.screens.top, page.names.find(name => name !== page.screens.top), 55)
        }
    }

    Board {
        id: plot
        visible: page.editable && page.split
        Layout.fillWidth: true
        implicitHeight: page.compact ? 272 : 250

        Item {
            id: chart
            anchors.fill: parent
            anchors.leftMargin: page.compact ? 14 : parent.width * 0.05
            anchors.rightMargin: anchors.leftMargin
            anchors.topMargin: 18
            anchors.bottomMargin: 18

            Rectangle {
                id: hostPanel
                objectName: "exitPreview"
                width: chart.width * 0.43
                height: parent.height
                radius: 12
                color: Theme.active
                border.color: Theme.dark ? "#375276" : "#c4d8ff"
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    spacing: 7
                    DeviceArt {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(134, parent.width * 0.85)
                    }
                    DfText {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: page.backend.localName
                        font.weight: Font.DemiBold
                    }
                    DfText {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("本机")
                        font.pixelSize: 13
                        color: Theme.muted
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    cursorShape: Qt.CrossCursor
                    function locate(mouse) {
                        if (pressed)
                            page.position = Math.max(0, Math.min(99, Math.round(100 * mouse.y / height)))
                    }
                    onPressed: mouse => locate(mouse)
                    onPositionChanged: mouse => locate(mouse)
                }
                Rectangle {
                    id: edge
                    anchors.right: parent.right
                    width: 7
                    height: parent.height
                    color: Theme.edge
                    radius: width / 2
                    Rectangle {
                        id: range
                        y: page.first * edge.height / 100
                        width: edge.width
                        height: (page.last - page.first) * edge.height / 100
                        radius: 3
                        color: Theme.action
                    }
                    Rectangle {
                        visible: page.two
                        y: range.y + range.height + 1
                        height: edge.height - y
                        width: edge.width
                        radius: 3
                        color: page.teal
                    }
                    Rectangle {
                        id: grip
                        objectName: "edgeGrip"
                        visible: page.two
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: range.height - height / 2
                        width: 28
                        height: 25
                        radius: 7
                        color: Theme.surface
                        border.color: Theme.edge
                        DfText { anchors.centerIn: parent; text: "="; font.bold: true; color: Theme.muted }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -7
                            preventStealing: true
                            cursorShape: Qt.SizeVerCursor
                            onPositionChanged: mouse => {
                                if (pressed) {
                                    const at = mapToItem(edge, mouse.x, mouse.y).y
                                    page.draft = Math.max(15, Math.min(85, Math.round(100 * at / edge.height)))
                                }
                            }
                            onReleased: page.applyEdge(page.screens.top, page.screens.bottom, page.cut)
                            onCanceled: page.draft = -1
                        }
                    }
                }
            }
            Repeater {
                model: page.two ? 2 : 1
                delegate: Rectangle {
                    id: endpoint
                    required property int index
                    readonly property bool highlighted: page.crossing && (index === 0) === page.upper
                    readonly property real pictureWidth: Math.min(70, width * 0.41)
                    x: chart.width * 0.61
                    width: chart.width - x
                    y: page.two ? index * (height + 12) : (chart.height - height) / 2
                    height: page.two ? (chart.height - 12) / 2 : chart.height * 0.62
                    radius: 12
                    color: highlighted ? Theme.tint : Theme.surface
                    border.color: highlighted ? page.routeColor : Theme.edge
                    border.width: highlighted ? 2 : 1
                    DeviceArt {
                        width: endpoint.pictureWidth
                        x: page.compact ? (parent.width - width) / 2 : 14
                        y: page.compact ? (parent.height - height - 40) / 2 : (parent.height - height) / 2
                        model: endpoint.index === 0 ? "monitor" : "dark"
                    }
                    Column {
                        x: page.compact ? 6 : endpoint.pictureWidth + 25
                        width: parent.width - x - 6
                        y: (parent.height - height + (page.compact ? endpoint.pictureWidth * 0.65 : 0)) / 2
                        spacing: 4
                        DfText {
                            width: parent.width
                            horizontalAlignment: page.compact ? Text.AlignHCenter : Text.AlignLeft
                            text: endpoint.index === 0 ? page.screens.top : page.screens.bottom
                            font.pixelSize: page.compact ? 12 : 14
                            font.weight: Font.DemiBold
                        }
                        DfText {
                            width: parent.width
                            horizontalAlignment: page.compact ? Text.AlignHCenter : Text.AlignLeft
                            color: endpoint.highlighted ? page.routeColor : Theme.muted
                            font.pixelSize: page.compact ? 11 : 12
                            text: endpoint.index === 0
                                  ? (page.two ? qsTr("上段 ") : qsTr("中段 ")) + page.first + "–" + page.last + "%"
                                  : qsTr("下段 ") + page.last + "–100%"
                        }
                    }
                }
            }
            Canvas {
                anchors.fill: parent
                readonly property real startY: page.position * height / 100
                readonly property real endY: page.two
                    ? (page.upper ? 0 : (height + 12) / 2) + page.landing * (height - 12) / 2
                    : height * (0.19 + page.landing * 0.62)
                readonly property color ink: page.routeColor
                readonly property bool reaches: page.crossing
                onStartYChanged: requestPaint()
                onEndYChanged: requestPaint()
                onInkChanged: requestPaint()
                onReachesChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const x = reaches ? width * 0.61 : hostPanel.width - 4
                    const y = reaches ? endY : startY
                    if (reaches) {
                        const mid = (hostPanel.width + x) / 2
                        ctx.strokeStyle = ink
                        ctx.lineWidth = 2
                        ctx.setLineDash([5, 4])
                        ctx.beginPath()
                        ctx.moveTo(hostPanel.width, startY)
                        ctx.bezierCurveTo(mid, startY, mid, y, x, y)
                        ctx.stroke()
                    }
                    ctx.fillStyle = ink
                    ctx.beginPath()
                    ctx.arc(x, y, 5, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.translate(x, y)
                    ctx.scale(1, y > height - 22 ? -1 : 1)
                    ctx.strokeStyle = Theme.surface
                    ctx.setLineDash([])
                    ctx.beginPath()
                    ctx.moveTo(0, 0)
                    ctx.lineTo(5, 16)
                    ctx.lineTo(8, 12)
                    ctx.lineTo(13, 19)
                    ctx.lineTo(17, 16)
                    ctx.lineTo(12, 10)
                    ctx.lineTo(17, 9)
                    ctx.closePath()
                    ctx.fill()
                    ctx.stroke()
                }
            }
        }
    }

    DfText {
        objectName: "screenLanding"
        visible: page.editable && page.split
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        color: page.routeColor
        font.pixelSize: 13
        font.weight: Font.Medium
        text: qsTr("本机右侧 %1%  →  ").arg(page.position) + (page.crossing
            ? qsTr("%1 左侧 %2%").arg(page.upper ? page.screens.top : page.screens.bottom).arg(Math.round(100 * page.landing))
            : qsTr("留在本机"))
    }
    Rectangle {
        visible: page.editable && page.split
        Layout.fillWidth: true
        implicitHeight: 1
        color: Theme.edge
    }

    GridLayout {
        visible: page.editable && page.split
        Layout.fillWidth: true
        columns: page.width < 430 ? 1 : 2
        columnSpacing: 32
        rowSpacing: 10
        Repeater {
            model: 2
            delegate: ColumnLayout {
                id: adjustment
                required property int index
                readonly property bool preview: index === 1
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    DfText {
                        Layout.fillWidth: true
                        text: adjustment.preview ? qsTr("鼠标移出位置") : page.two ? qsTr("分界位置") : qsTr("顶部和底部各保留")
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    DfText {
                        font.pixelSize: 13
                        color: Theme.blue
                        text: (adjustment.preview ? page.position : page.cut) + "%"
                    }
                }
                Slider {
                    id: slider
                    objectName: adjustment.preview ? "exitPosition" : "splitPercent"
                    Layout.fillWidth: true
                    from: adjustment.preview || !page.two ? 0 : 15
                    to: adjustment.preview ? 99 : page.two ? 85 : 40
                    stepSize: 1
                    snapMode: Slider.SnapAlways
                    value: adjustment.preview ? page.position : page.cut
                    horizontalPadding: 0
                    implicitHeight: 27
                    background: Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: slider.width
                        height: 7
                        radius: 4
                        color: Theme.edge
                        Rectangle {
                            height: parent.height
                            radius: 4
                            width: slider.handle.x + slider.handle.width / 2
                            color: Theme.action
                        }
                    }
                    handle: Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: slider.visualPosition * (slider.availableWidth - width)
                        implicitWidth: 16
                        implicitHeight: 16
                        radius: 8
                        color: Theme.action
                        border.width: slider.visualFocus ? 2 : 0
                        border.color: Theme.ink
                    }
                    Accessible.name: adjustment.preview ? qsTr("鼠标移出位置") : qsTr("跨屏范围")
                    onMoved: {
                        if (adjustment.preview)
                            page.position = Math.round(value)
                        else if (pressed)
                            page.draft = Math.round(value)
                        else
                            page.applyEdge(page.screens.top, page.screens.bottom, Math.round(value))
                    }
                    onPressedChanged: {
                        if (!pressed && !adjustment.preview && page.draft >= 0)
                            page.applyEdge(page.screens.top, page.screens.bottom, page.cut)
                    }
                }
            }
        }
    }
    DfText {
        visible: page.editable && page.split && !!text
        Layout.fillWidth: true
        font.pixelSize: 13
        color: Theme.muted
        wrapMode: Text.Wrap
        text: {
            const other = page.screens.directions.map((name, index) =>
                name && name !== page.screens.top && name !== page.screens.bottom
                ? name + " · " + page.labels[index] : "").filter(Boolean)
            return other.length ? qsTr("其他位置　") + other.join("，") : ""
        }
    }

    ControlSelection {
        visible: page.editable || serving
        compact: page.compact
        Layout.fillWidth: true
        backend: page.backend
        suggested: !page.editable ? "" : page.split
            ? (page.crossing ? (page.upper ? page.screens.top : page.screens.bottom) : page.backend.localName)
            : page.choice >= 0 ? page.screens.directions[page.choice] : ""
    }
}
