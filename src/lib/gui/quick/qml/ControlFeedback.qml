// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models

Item {
    id: feedback

    required property var backend
    property string name
    property int number: 0
    property color accent: Theme.action
    property real intensity: 0
    readonly property bool presenting: timeout.running && (!!number || backend.indicators)
    readonly property bool flash: intensity > 0 && !!backend.edgeGlow && backend.indicators
    readonly property int overlayFlags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
                                       | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
                                       | Qt.NoDropShadowWindowHint

    enabled: false
    z: 20

    Connections {
        target: feedback.backend
        function onShowIndicator(name, number) {
            if (!number && !feedback.backend.indicators)
                return
            feedback.name = name
            feedback.number = number
            feedback.accent = Theme.colors[feedback.backend.indicatorColor(name)] || Theme.action
            timeout.interval = number ? 3200 : 1300
            timeout.restart()
            fade.stop()
            feedback.intensity = 0
            if (!number && feedback.backend.edgeGlow)
                fade.restart()
        }
    }

    NumberAnimation {
        id: fade
        target: feedback
        property: "intensity"
        from: 1
        to: 0
        duration: 1050
        easing.type: Easing.OutQuad
    }
    Timer { id: timeout }

    component LabelPanel: Rectangle {
        radius: 16
        color: Theme.dark ? "#ed222836" : "#f6ffffff"
        border.color: feedback.accent
        border.width: 2
        Column {
            anchors.centerIn: parent
            spacing: 4
            width: parent.width - 32
            DfText {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 64
                font.bold: true
                visible: !!feedback.number
                color: feedback.accent
                text: feedback.number
            }
            DfText {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 16
                font.weight: Font.DemiBold
                text: feedback.number ? feedback.name : qsTr("正在控制  %1").arg(feedback.name)
            }
        }
    }

    Window {
        objectName: "controlIndicator"
        visible: Theme.desktopOverlay && feedback.presenting
        transientParent: null
        flags: feedback.overlayFlags
        color: "transparent"
        width: 290
        height: feedback.number ? 154 : 60
        x: feedback.Screen.virtualX + Math.round((feedback.Screen.width - width) / 2)
        y: feedback.Screen.virtualY + (feedback.number ? Math.round((feedback.Screen.height - height) / 2) : 42)
        LabelPanel { anchors.fill: parent; anchors.margins: 4 }
    }

    // Four thin, input-transparent strips per display avoid full-screen
    // windows, large frame buffers and changes to macOS desktop spaces.
    Instantiator {
        active: Theme.desktopOverlay && !!feedback.backend.edgeGlow && feedback.backend.indicators
        model: Application.screens.length * 4
        delegate: Window {
            id: strip

            required property int index
            readonly property var monitor: Application.screens[Math.floor(index / 4)]
            readonly property int side: index % 4
            readonly property bool horizontal: side === 0 || side === 2

            objectName: "controlEdge_" + index
            screen: monitor || null
            flags: feedback.overlayFlags
            transientParent: null
            visible: feedback.flash && !!monitor
            color: "transparent"
            width: horizontal ? monitor?.width || 1 : 16
            height: horizontal ? 16 : monitor?.height || 1
            x: (monitor?.virtualX || 0) + (side === 1 ? (monitor?.width || 0) - width : 0)
            y: (monitor?.virtualY || 0) + (side === 2 ? (monitor?.height || 0) - height : 0)

            Rectangle {
                anchors.fill: parent
                opacity: feedback.intensity
                rotation: strip.side === 1 || strip.side === 2 ? 180 : 0
                gradient: Gradient {
                    orientation: strip.horizontal ? Gradient.Vertical : Gradient.Horizontal
                    GradientStop { position: 0; color: feedback.accent }
                    GradientStop { position: 0.14; color: Qt.alpha(feedback.accent, 0.6) }
                    GradientStop { position: 1; color: Qt.alpha(feedback.accent, 0) }
                }
            }
        }
    }

    // Compositors without predictable window positioning or click-through
    // get an in-window overlay. No new window is shown in that case.
    Rectangle {
        objectName: "inlineEdge"
        anchors.fill: parent
        visible: !Theme.desktopOverlay && feedback.flash
        color: "transparent"
        opacity: feedback.intensity
        border.color: feedback.accent
        border.width: 4
    }
    LabelPanel {
        objectName: "inlineIndicator"
        visible: !Theme.desktopOverlay && feedback.presenting
        width: Math.min(290, parent.width - 24)
        height: feedback.number ? 154 : 60
        anchors.horizontalCenter: parent.horizontalCenter
        y: feedback.number ? (feedback.height - height) / 2 : 20
    }
}
