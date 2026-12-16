//
// ScreenGeometry.swift: display geometry of the emulated screen.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics

/// Texture filter of the presentation.
public enum ScreenFilter: String, CaseIterable, Sendable, Codable {
    /// Nearest neighbour: crisp, uneven at non-integer scales.
    case nearest
    /// Bilinear: smooth, blurry.
    case linear
    /// Integer prescale with nearest neighbour, then bilinear for the rest:
    /// crisp and even at any scale.
    case sharpBilinear
}

/// Pixel aspect of the presentation.
public enum AspectMode: String, CaseIterable, Sendable, Codable {
    /// Square pixels: 640 x 400 shows as 16:10.
    case squarePixels
    /// The picture fills a 4:3 display, as on a CRT (640 x 400 shows as
    /// 640 x 480).
    case fourByThree
}

/// Pure geometry used by the renderer, the window and the tests.
public enum ScreenGeometry {
    /// Size of the picture at scale 1, in points, for a frame of the given
    /// pixel size.
    public static func displaySize(width: Int, height: Int, aspect: AspectMode) -> CGSize {
        guard width > 0, height > 0 else { return .zero }
        switch aspect {
        case .squarePixels:
            return CGSize(width: width, height: height)
        case .fourByThree:
            return CGSize(width: Double(width), height: Double(width) * 3 / 4)
        }
    }

    public static func displaySize(_ size: ScreenSize, aspect: AspectMode) -> CGSize {
        displaySize(width: size.width, height: size.height, aspect: aspect)
    }

    /// The largest rectangle with the content's aspect ratio that fits in
    /// bounds, centred. With integerScale, the scale is rounded down to a
    /// whole number (at least 1) when that fits.
    public static func fit(_ content: CGSize, in bounds: CGSize, integerScale: Bool = false) -> CGRect {
        guard content.width > 0, content.height > 0, bounds.width > 0, bounds.height > 0 else { return .zero }
        var scale = min(bounds.width / content.width, bounds.height / content.height)
        if integerScale, scale >= 1 {
            scale = scale.rounded(.down)
        }
        let size = CGSize(width: content.width * scale, height: content.height * scale)
        return CGRect(x: (bounds.width - size.width) / 2, y: (bounds.height - size.height) / 2,
                      width: size.width, height: size.height)
    }

    /// Same as fit, rounded to whole pixels (for a Metal viewport).
    public static func pixelFit(_ content: CGSize, in bounds: CGSize) -> CGRect {
        let r = fit(content, in: bounds)
        let width = r.width.rounded()
        let height = r.height.rounded()
        return CGRect(x: ((bounds.width - width) / 2).rounded(.down),
                      y: ((bounds.height - height) / 2).rounded(.down),
                      width: width, height: height)
    }

    /// Integer prescale of the sharp-bilinear filter on one axis: how many
    /// destination pixels per source pixel can be filled by nearest
    /// neighbour before bilinear filtering does the rest (at least 1).
    public static func sharpPrescale(source: Int, destination: Double) -> Double {
        guard source > 0, destination > 0 else { return 1 }
        return max(1, (destination / Double(source)).rounded(.down))
    }

    /// Window content size for a whole-number zoom of the picture.
    public static func zoomedSize(_ size: ScreenSize, aspect: AspectMode, zoom: Double) -> CGSize {
        let base = displaySize(size, aspect: aspect)
        return CGSize(width: (base.width * zoom).rounded(), height: (base.height * zoom).rounded())
    }
}
