#!/usr/bin/env swift
//
// make-app-icon.swift: draws NP2A's placeholder app icon (an original
// drawing: a beige computer screen with a green prompt and a floppy slot)
// and writes the PNGs of App/macOS/Assets.xcassets/AppIcon.appiconset.
//
// usage: swift Scripts/make-app-icon.swift [appiconset-dir]
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import CoreText
import Foundation
import ImageIO

let outputDirectory = CommandLine.arguments.count > 1
    ? CommandLine.arguments[1]
    : "App/macOS/Assets.xcassets/AppIcon.appiconset"

func color(_ r: Double, _ g: Double, _ b: Double, _ a: Double = 1) -> CGColor {
    CGColor(srgbRed: r, green: g, blue: b, alpha: a)
}

func roundedRect(_ rect: CGRect, _ radius: CGFloat) -> CGPath {
    CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil)
}

func drawIcon(size: Int) -> CGImage {
    let s = CGFloat(size)
    let space = CGColorSpace(name: CGColorSpace.sRGB)!
    let context = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0,
                            space: space, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.scaleBy(x: s / 1024, y: s / 1024)

    // Body: the macOS icon grid's rounded square (824 x 824 at 1024).
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    context.saveGState()
    context.setShadow(offset: CGSize(width: 0, height: -12), blur: 28, color: color(0, 0, 0, 0.35))
    context.addPath(roundedRect(body, 185))
    context.setFillColor(color(0.86, 0.84, 0.77))
    context.fillPath()
    context.restoreGState()
    context.saveGState()
    context.addPath(roundedRect(body, 185))
    context.clip()
    let gradient = CGGradient(colorsSpace: space,
                              colors: [color(0.93, 0.91, 0.84), color(0.78, 0.76, 0.68)] as CFArray,
                              locations: [0, 1])!
    context.drawLinearGradient(gradient, start: CGPoint(x: 0, y: 924), end: CGPoint(x: 0, y: 100), options: [])
    context.restoreGState()

    // Screen bezel and glass.
    let bezel = CGRect(x: 180, y: 360, width: 664, height: 480)
    context.addPath(roundedRect(bezel, 48))
    context.setFillColor(color(0.35, 0.34, 0.31))
    context.fillPath()
    let glass = bezel.insetBy(dx: 30, dy: 30)
    context.addPath(roundedRect(glass, 28))
    context.setFillColor(color(0.04, 0.09, 0.06))
    context.fillPath()

    // Scanlines.
    context.saveGState()
    context.addPath(roundedRect(glass, 28))
    context.clip()
    context.setFillColor(color(0.2, 0.9, 0.45, 0.06))
    var y = glass.minY
    while y < glass.maxY {
        context.fill(CGRect(x: glass.minX, y: y, width: glass.width, height: 6))
        y += 14
    }
    context.restoreGState()

    // Prompt "A>" and a block cursor.
    let font = CTFontCreateWithName("Menlo-Bold" as CFString, 150, nil)
    let attributes: [NSAttributedString.Key: Any] = [
        NSAttributedString.Key(kCTFontAttributeName as String): font,
        NSAttributedString.Key(kCTForegroundColorAttributeName as String): color(0.35, 1.0, 0.55),
    ]
    let line = CTLineCreateWithAttributedString(NSAttributedString(string: "A>", attributes: attributes))
    context.textPosition = CGPoint(x: glass.minX + 60, y: glass.midY - 50)
    CTLineDraw(line, context)
    context.setFillColor(color(0.35, 1.0, 0.55))
    context.fill(CGRect(x: glass.minX + 290, y: glass.midY - 55, width: 80, height: 22))

    // Floppy slot and a lamp.
    let slot = CGRect(x: 300, y: 215, width: 424, height: 44)
    context.addPath(roundedRect(slot, 22))
    context.setFillColor(color(0.25, 0.24, 0.22))
    context.fillPath()
    context.addPath(roundedRect(slot.insetBy(dx: 18, dy: 16), 6))
    context.setFillColor(color(0.08, 0.08, 0.08))
    context.fillPath()
    context.addEllipse(in: CGRect(x: 760, y: 222, width: 30, height: 30))
    context.setFillColor(color(0.2, 0.85, 0.35))
    context.fillPath()

    return context.makeImage()!
}

func writePNG(_ image: CGImage, to path: String) {
    let url = URL(fileURLWithPath: path)
    guard let destination = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil) else {
        fatalError("cannot create \(path)")
    }
    CGImageDestinationAddImage(destination, image, nil)
    guard CGImageDestinationFinalize(destination) else { fatalError("cannot write \(path)") }
}

try FileManager.default.createDirectory(atPath: outputDirectory, withIntermediateDirectories: true)
var images: [[String: String]] = []
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = points * scale
        let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
        writePNG(drawIcon(size: pixels), to: outputDirectory + "/" + name)
        images.append(["filename": name, "idiom": "mac", "scale": "\(scale)x", "size": "\(points)x\(points)"])
    }
}
let contents: [String: Any] = ["images": images, "info": ["author": "xcode", "version": 1]]
let json = try JSONSerialization.data(withJSONObject: contents, options: [.prettyPrinted, .sortedKeys])
try json.write(to: URL(fileURLWithPath: outputDirectory + "/Contents.json"))
print("wrote \(images.count) icons to \(outputDirectory)")
