// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: banner

    required property var backend
    readonly property bool narrow: width < 500
    readonly property bool pairingSupported: !!backend.pair
    readonly property bool hasCode: pairingSupported && backend.deviceCode.length === 6
    readonly property bool hidden: pairingSupported && !backend.visibleToPeers
    signal copyRequested()

    implicitHeight: narrow ? 134 + details.implicitHeight : Math.max(222, details.implicitHeight + 48)

    Canvas {
        id: backdrop

        anchors.fill: parent
        property bool dark: Theme.dark

        onDarkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.save()
            ctx.beginPath()
            ctx.roundedRect(0, 0, width, height, 17, 17)
            ctx.clip()
            const gradient = ctx.createLinearGradient(0, 0, width, height)
            gradient.addColorStop(0, dark ? "#192d43" : "#eaf5ff")
            gradient.addColorStop(.55, dark ? "#202c48" : "#edf3ff")
            gradient.addColorStop(1, dark ? "#2b2845" : "#eeedff")
            ctx.fillStyle = gradient
            ctx.fillRect(0, 0, width, height)
            const cx = computer.x + computer.width / 2
            const cy = computer.height * 0.46
            const glow = ctx.createRadialGradient(cx, cy, 0, cx, cy, computer.width * 0.69)
            glow.addColorStop(0, dark ? "#284a7b" : "#c9e1ff")
            glow.addColorStop(1, dark ? "#00233f69" : "#00d3e6ff")
            ctx.fillStyle = glow
            ctx.fillRect(0, 0, width, height)

            ctx.translate(cx, cy)
            ctx.rotate(banner.narrow ? -0.15 : -0.31)
            ctx.strokeStyle = dark ? "#578cd4" : "#92b7fb"
            for (let i = 0; i < 4; ++i) {
                const w = computer.width * (0.81 + 0.32 * i)
                const h = computer.height * (0.59 + 0.3 * i)
                ctx.globalAlpha = 0.54 - i * 0.14
                ctx.beginPath()
                ctx.ellipse(-w / 2, -h / 2, w, h)
                ctx.stroke()
            }
            ctx.restore()
        }
    }

    Item {
        id: computer

        width: banner.narrow ? 280 : banner.width * 0.47
        height: banner.narrow ? 114 : banner.height
        x: banner.narrow ? (banner.width - width) / 2 : 0

        Repeater {
            model: [[0.22, 0.28], [0.89, 0.27], [0.72, 0.78], [0.1, 0.74]]

            Rectangle {
                required property var modelData

                x: modelData[0] * computer.width
                y: modelData[1] * computer.height
                width: 11
                height: width
                radius: width / 2
                border.color: "white"
                border.width: 1.5
                gradient: Gradient {
                    GradientStop { position: 0; color: "#76baff" }
                    GradientStop { position: 1; color: "#337bfe" }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: width
                    radius: width / 2
                    color: "#185b9aff"
                }
            }
        }
        DeviceArt {
            id: art
            anchors.centerIn: parent
            anchors.verticalCenterOffset: banner.narrow ? 3 : -9
            width: banner.narrow ? 131 : Math.min(computer.width * 0.55, 175)
        }
        DfText {
            anchors.top: art.bottom
            anchors.topMargin: 10
            width: parent.width * 0.82
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !banner.narrow
            text: banner.backend.localName
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: Theme.dark ? "#dbe7fa" : "#425880"
        }
    }

    ColumnLayout {
        id: details

        x: banner.narrow ? 12 : computer.width + 10
        y: banner.narrow ? computer.height : (banner.height - height) / 2
        width: banner.width - x - (banner.narrow ? 12 : 22)
        spacing: 8

        DfText {
            Layout.alignment: banner.narrow ? Qt.AlignHCenter : Qt.AlignLeft
            text: banner.pairingSupported ? qsTr("本机设备码") : qsTr("本机地址")
            font.weight: Font.DemiBold
            font.pixelSize: 15
            color: Theme.dark ? "#dce7ff" : "#374765"
        }
        RowLayout {
            Layout.fillWidth: !banner.hasCode && !banner.narrow
            Layout.alignment: banner.narrow ? Qt.AlignHCenter : Qt.AlignLeft
            Layout.maximumWidth: details.width
            spacing: 10

            DfText {
                id: code
                objectName: "deviceCode"
                Layout.fillWidth: !banner.hasCode && !banner.narrow
                Layout.maximumWidth: banner.hasCode ? details.width - 45 : details.width
                Layout.alignment: banner.narrow ? Qt.AlignHCenter : Qt.AlignLeft
                horizontalAlignment: banner.narrow ? Text.AlignHCenter : Text.AlignLeft
                text: {
                    if (!banner.pairingSupported)
                        return banner.backend.primaryAddress || qsTr("暂无局域网 IPv4")
                    if (banner.hidden)
                        return qsTr("已隐藏")
                    const digits = banner.backend.deviceCode
                    return banner.hasCode ? digits.slice(0, 3) + " " + digits.slice(3) : qsTr("暂不可用")
                }
                color: Theme.dark ? "#ffffff" : "#152a57"
                font.weight: Font.DemiBold
                font.pixelSize: banner.hasCode ? Math.min(41, (details.width - 46) / 4.7) : 28
                font.letterSpacing: banner.hasCode ? 2 : 0
                minimumPixelSize: 15
                fontSizeMode: Text.HorizontalFit
            }
            DfButton {
                id: copyButton
                objectName: "copyDeviceCode"
                visible: banner.hasCode && !banner.hidden
                Accessible.name: qsTr("复制本机设备码")
                kind: "link"
                glyph: "copy"
                onClicked: banner.copyRequested()
                background: Rectangle {
                    radius: 10
                    color: copyButton.hovered ? Theme.surface : Theme.dark ? "#10ffffff" : "#b8ffffff"
                    border.color: copyButton.visualFocus ? Theme.blue : "#22718fd6"
                }
            }
        }
        DfText {
            Layout.fillWidth: true
            horizontalAlignment: banner.narrow ? Text.AlignHCenter : Text.AlignLeft
            wrapMode: Text.Wrap
            lineHeight: 1.35
            font.pixelSize: details.width < 300 ? 12 : 13
            color: Theme.dark ? "#b4c3e0" : "#5e6c8a"
            text: !banner.pairingSupported ? (banner.backend.primaryAddress
                ? qsTr("共用本机键鼠时，请在另一台电脑上手动连接此地址。") : qsTr("请在「连接诊断」查看其他地址。"))
                : banner.hidden ? qsTr("本机已隐藏，附近的电脑无法发现本机。")
                : banner.hasCode ? qsTr("在另一台电脑上选择本机，输入此码即可配对。")
                : qsTr("设备码暂不可用，请到「连接诊断」检查配对端口和证书。")
        }
        DfText {
            objectName: "discoveryLanAddress"
            visible: banner.pairingSupported
            Layout.fillWidth: true
            horizontalAlignment: banner.narrow ? Text.AlignHCenter : Text.AlignLeft
            wrapMode: Text.Wrap
            font.pixelSize: 13
            color: Theme.dark ? "#dbe7fa" : "#425880"
            text: banner.backend.primaryAddress ? qsTr("本机地址  %1").arg(banner.backend.primaryAddress)
                : qsTr("暂无局域网 IPv4，请在「连接诊断」查看其他地址。")
        }
        DfButton {
            Layout.alignment: banner.narrow ? Qt.AlignHCenter : Qt.AlignLeft
            visible: banner.hidden
            kind: "link"
            text: qsTr("允许被发现")
            onClicked: banner.backend.setVisibleToPeers(true)
        }
    }
}
