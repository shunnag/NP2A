//
// WindowPlacement.swift: window frames that stay on the screen.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics

/// Geometry for windows on a screen, in macOS screen coordinates (y up),
/// as plain values so that it can be tested.
public enum WindowPlacement {
    /// frame moved to the middle of the visible area (a window's first
    /// place, before the person has moved it); one larger than the area
    /// is placed as keepInside places it.
    public static func centred(_ frame: CGRect, visible: CGRect) -> CGRect {
        guard !visible.isEmpty, !frame.isEmpty else { return frame }
        var result = frame
        result.origin.x = (visible.midX - frame.width / 2).rounded()
        result.origin.y = (visible.midY - frame.height / 2).rounded()
        return keepInside(result, visible: visible)
    }

    /// frame, moved (never resized) so that it lies on the screen's visible
    /// area. A frame that already does stays where it is; one that does not
    /// keeps margin from the edges it is moved to. A frame taller than the
    /// area keeps its top (title bar) on it; one wider keeps its left edge.
    public static func keepInside(_ frame: CGRect, visible: CGRect, margin: CGFloat = 0) -> CGRect {
        guard !visible.isEmpty, !frame.isEmpty else { return frame }
        // Half a point of slack for frames that AppKit rounds.
        if visible.insetBy(dx: -0.5, dy: -0.5).contains(frame) { return frame }
        let area = visible.insetBy(dx: min(margin, visible.width / 4), dy: min(margin, visible.height / 4))
        var result = frame
        if frame.width > area.width {
            result.origin.x = max(area.minX, visible.minX)
        } else {
            result.origin.x = min(max(frame.minX, area.minX), area.maxX - frame.width)
        }
        if frame.height > area.height {
            result.origin.y = (frame.height > visible.height ? visible.maxY : area.maxY) - frame.height
        } else {
            result.origin.y = min(max(frame.minY, area.minY), area.maxY - frame.height)
        }
        return result
    }

    /// The tallest content a window can have and still fit on the visible
    /// area with margin above and below: visibleHeight less the margins
    /// and the window's chrome (title bar, toolbar, padding), within
    /// minimum...maximum.
    public static func maxContentHeight(visibleHeight: CGFloat, chrome: CGFloat, margin: CGFloat,
                                        minimum: CGFloat, maximum: CGFloat) -> CGFloat {
        min(maximum, max(minimum, (visibleHeight - 2 * margin - chrome).rounded(.down)))
    }

    /// The largest of factors at which content (scaled; chrome is added
    /// unscaled) fits size, or the smallest factor where none does.
    public static func largestFactor(_ factors: [Double], content: CGSize, chrome: CGSize, fitting size: CGSize) -> Double {
        let sorted = factors.sorted()
        guard let smallest = sorted.first else { return 1 }
        return sorted.last { factor in
            content.width * factor + chrome.width <= size.width + 0.5
                && content.height * factor + chrome.height <= size.height + 0.5
        } ?? smallest
    }
}
