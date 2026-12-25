// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick

Item {
    id: art

    property string model: "laptop"
    readonly property bool monitor: model === "monitor"

    implicitWidth: 62
    implicitHeight: width * (monitor ? 0.68 : 0.61)
    Image {
        anchors.fill: parent
        source: "assets/" + art.model + ".svg"
        sourceSize.width: 400
        sourceSize.height: art.monitor ? 272 : 244
        smooth: true
        mipmap: true
    }

    Image {
        x: art.width * (art.monitor ? 0.055 : 0.11)
        y: art.width * (art.monitor ? 0.03 : 0.045)
        width: art.width * (art.monitor ? 0.89 : 0.78)
        height: art.width * (art.monitor ? 0.495 : 0.48)
        source: "assets/" + art.model + "-screen.svg"
        sourceSize.width: 320
        sourceSize.height: 200
        smooth: true
        mipmap: true
        Rectangle {
            visible: art.model === "laptop"
            anchors.horizontalCenter: parent.horizontalCenter
            y: -1
            width: art.width * 0.12
            height: 1 + art.width * 0.021
            radius: height / 3
            color: "#111521"
        }
    }
}
