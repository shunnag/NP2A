//
// DriveIcon.swift: the symbols of the drive buttons in the toolbar.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import SwiftUI

/// The symbol of a drive's toolbar button. SF Symbols has no floppy disk,
/// and its drive symbols look alike at toolbar size, so the floppy drives
/// get a drawn 3.5-inch disk with the drive's number on its label: FDD1,
/// FDD2 and the hard disk (an SF Symbol) differ also in Icon Only mode.
enum DriveIcon: Equatable {
    case system(String)
    /// drive: 0 for FDD1; hasDisk: drawn filled.
    case floppy(drive: Int, hasDisk: Bool)

    @MainActor var image: Image {
        switch self {
        case .system(let name):
            Image(systemName: name)
        case .floppy(let drive, let hasDisk):
            Image(nsImage: Self.floppyImage(number: drive + 1, filled: hasDisk))
        }
    }

    @MainActor private static var cache: [String: NSImage] = [:]

    /// A template image (it takes the toolbar's colours), 18 points square
    /// as the toolbar's symbols.
    @MainActor static func floppyImage(number: Int, filled: Bool) -> NSImage {
        let key = "\(number)-\(filled)"
        if let image = cache[key] { return image }
        let image = NSImage(size: NSSize(width: 18, height: 18), flipped: true) { _ in
            drawFloppy(number: number, filled: filled)
            return true
        }
        image.isTemplate = true
        cache[key] = image
        return image
    }

    /// The disk: a body with a cut corner (top right), the shutter at the
    /// top and the label at the bottom with the number on it.
    nonisolated private static func drawFloppy(number: Int, filled: Bool) {
        NSColor.black.set()
        let body = NSBezierPath()
        let (left, top, right, bottom, cut, corner): (CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat) =
            (2, 1.5, 16, 16.5, 2.5, 1.2)
        body.move(to: NSPoint(x: left + corner, y: top))
        body.line(to: NSPoint(x: right - cut, y: top))
        body.line(to: NSPoint(x: right, y: top + cut))
        body.line(to: NSPoint(x: right, y: bottom - corner))
        body.line(to: NSPoint(x: right - corner, y: bottom))
        body.line(to: NSPoint(x: left + corner, y: bottom))
        body.line(to: NSPoint(x: left, y: bottom - corner))
        body.line(to: NSPoint(x: left, y: top + corner))
        body.close()
        body.lineWidth = 1.3
        body.lineJoinStyle = .round
        let shutter = NSRect(x: 5.5, y: top, width: 7, height: 4.5)
        let slot = NSRect(x: 9, y: top + 1, width: 1.5, height: 2.5)
        // Leave a point above and below the digit inside the label's border.
        let label = NSRect(x: 4.5, y: 7, width: 9, height: 9)
        let context = NSGraphicsContext.current
        if filled {
            body.fill()
            context?.compositingOperation = .destinationOut
            NSBezierPath(rect: label.insetBy(dx: 1, dy: 1)).fill()
            NSBezierPath(rect: slot).fill()
            context?.compositingOperation = .sourceOver
        } else {
            body.stroke()
            let outline = NSBezierPath(rect: shutter.insetBy(dx: 0.5, dy: 0.5))
            outline.lineWidth = 1
            outline.stroke()
            NSBezierPath(rect: slot).fill()
            let labelOutline = NSBezierPath(rect: label.insetBy(dx: 0.5, dy: 0.5))
            labelOutline.lineWidth = 1
            labelOutline.stroke()
        }
        let text = NSAttributedString(string: "\(number)", attributes: [
            .font: NSFont.monospacedDigitSystemFont(ofSize: 7, weight: .bold),
            .foregroundColor: NSColor.black,
        ])
        let size = text.size()
        text.draw(at: NSPoint(x: label.midX - size.width / 2, y: label.midY - size.height / 2))
    }
}
