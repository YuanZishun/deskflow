// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

pragma Singleton
import QtQuick

QtObject {
    property string preference: "auto"
    readonly property bool desktopOverlay: ["cocoa", "windows", "xcb"].includes(Qt.platform.pluginName)
    readonly property SystemPalette system: SystemPalette {}
    readonly property bool dark: preference === "dark"
                                || (preference === "auto" && system.window.hslLightness < 0.5)
    readonly property var colors: ["#3578ff", "#0eae97", "#9764ee", "#f08643", "#e2558e"]
    readonly property color ink: dark ? "#f0f3fa" : "#181e2c"
    readonly property color muted: dark ? "#a7b0c0" : "#687284"
    readonly property color faint: dark ? "#9ba7bb" : "#858e9f"
    readonly property color surface: dark ? "#1b1d24" : "#ffffff"
    readonly property color rail: dark ? "#14161d" : "#f5f7fb"
    readonly property color rule: dark ? "#2e323d" : "#e9ecf2"
    readonly property color edge: dark ? "#3a4050" : "#dfe4ec"
    readonly property color soft: dark ? "#252a34" : "#f5f7fa"
    readonly property color blue: dark ? "#85aaff" : "#2762ef"
    readonly property color action: "#2965f4"
    readonly property color tint: dark ? "#222f4b" : "#edf3ff"
    readonly property color active: dark ? "#243456" : "#e4edff"
    readonly property color green: dark ? "#55dcae" : "#11825d"
    readonly property color red: dark ? "#ff8b85" : "#ce3d39"
}
