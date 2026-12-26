// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: MIT

import AppKit

// Match the point coordinates in desklink-dmg.py. Finder draws both draggable icons and labels.
func color(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat, alpha: CGFloat = 1) -> NSColor {
    NSColor(srgbRed: r / 255, green: g / 255, blue: b / 255, alpha: alpha)
}

func draw(_ scale: Int, to url: URL) throws {
    let bounds = NSRect(x: 0, y: 0, width: 660, height: 396)
    let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 660 * scale, pixelsHigh: 396 * scale,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    image.size = bounds.size
    NSGraphicsContext.saveGraphicsState()
    defer { NSGraphicsContext.restoreGraphicsState() }
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: image)
    NSGradient(colors: [color(226, 229, 255), color(247, 248, 255), color(223, 249, 246)])!
        .draw(in: bounds, angle: 12)

    func centered(_ text: String, y: CGFloat, size: CGFloat, weight: NSFont.Weight, ink: NSColor) {
        let line = NSAttributedString(string: text, attributes: [
            .font: NSFont.systemFont(ofSize: size, weight: weight), .foregroundColor: ink
        ])
        line.draw(at: NSPoint(x: round(bounds.midX - line.size().width / 2),
                              y: round(bounds.height - y - line.size().height / 2)))
    }
    centered("DeskLink", y: 54, size: 29, weight: .semibold, ink: color(29, 34, 78))
    let arrow = NSBezierPath()
    arrow.lineWidth = 5
    arrow.lineCapStyle = .round
    arrow.lineJoinStyle = .round
    arrow.move(to: NSPoint(x: 298, y: 212))
    arrow.line(to: NSPoint(x: 362, y: 212))
    arrow.move(to: NSPoint(x: 346, y: 228))
    arrow.line(to: NSPoint(x: 362, y: 212))
    arrow.line(to: NSPoint(x: 346, y: 196))
    color(74, 73, 215).setStroke()
    arrow.stroke()
    centered("将 DeskLink 拖入「应用程序」文件夹", y: 318, size: 17, weight: .medium, ink: color(39, 43, 81))
    centered("Drag DeskLink to the Applications folder", y: 347, size: 14, weight: .regular, ink: color(85, 92, 130))
    try image.representation(using: .png, properties: [:])!.write(to: url)
}

let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try draw(1, to: folder.appendingPathComponent("background.png"))
try draw(2, to: folder.appendingPathComponent("background@2x.png"))
