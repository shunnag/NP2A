// Check the 640 x 480 scanout captured at each VIDEO7.EXE /step prompt.
// Pass a filename prefix. The first and last suffixes are v01.png and
// v92.png. Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
import Foundation
import ImageIO
import CoreGraphics

struct InputError: Error, CustomStringConvertible {
    let description: String
    init(_ description: String) { self.description = description }
}

func readFrame(_ path: String) throws -> [UInt8] {
    let url = URL(fileURLWithPath: path)
    guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil),
          image.width == 640, image.height == 480 else {
        throw InputError("Expected a 640 x 480 frame at \(path)")
    }
    var rgba = [UInt8](repeating: 0, count: 640 * 480 * 4)
    try rgba.withUnsafeMutableBytes { buffer in
        guard let canvas = CGContext(
            data: buffer.baseAddress, width: 640, height: 480, bitsPerComponent: 8,
            bytesPerRow: 640 * 4, space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
        ) else { throw InputError("Cannot allocate the bitmap") }
        canvas.draw(image, in: CGRect(x: 0, y: 0, width: 640, height: 480))
    }
    return rgba
}

enum Phase: String, CaseIterable {
    case show, move, eighth, fifth, six, eight, mask, key, flip, hide, copy, free
    var crop: (Int, Int) {
        switch self {
        case .fifth: return (120, 60)
        case .six: return (96, 64)
        case .eight: return (80, 56)
        default: return (128, 64)
        }
    }
    var bounds: (Int, Int, Int, Int) {
        switch self {
        case .show: return (36, 50, 256, 128)
        case .move: return (320, 128, 256, 128)
        case .eighth: return (22, 30, 16, 8)
        case .fifth: return (91, 47, 24, 12)
        case .six: return (32, 48, 576, 384)
        case .eight: return (0, 16, 640, 448)
        case .mask, .key, .flip: return (148, 240, 200, 104)
        case .copy: return (0, 0, 128, 64)
        case .hide, .free: return (0, 0, 0, 0)
        }
    }
}

// Precomputed RGB values for the four pairs of VIDEO7. The bottom
// half alternates Y with studio black at the same chroma. Interpolate
// with floating point here, independently of the integer host mixer.
func reference(_ x: Int, _ y: Int, _ phase: Phase, _ chain: Bool) -> Int {
    let magenta = (x ^ y) & 32 != 0
    let background = magenta ? 0xff00ff : 0x00ffff
    let (left, top, width, height) = phase.bounds
    guard x >= left, y >= top, x < left + width, y < top + height else { return background }
    if phase == .mask && !magenta { return background }
    if (phase == .key || phase == .flip) && magenta { return background }
    let reverse = phase == .flip || (phase == .copy && chain)
    func rgb(_ column: Int, _ row: Int) -> Int {
        let index = reverse ? 3 - column / 40 : column / 40
        if row >= 34 && column % 2 == 1 { return [0xb30000, 0x006900, 0x0000e2, 0][index] }
        return [0xff0000, 0x00ff01, 0x0000ff, 0xffffff][index]
    }
    // The two reduction cases cover exact groups of 5 x 5 and 8 x 8
    // source pixels. Accumulate them directly, before round-to-nearest.
    if phase == .eighth || phase == .fifth {
        let n = phase == .eighth ? 8 : 5
        var red = 0, green = 0, blue = 0
        for j in 0..<n {
            for i in 0..<n {
                let pixel = rgb(3 + n * (x - left) + i, 2 + n * (y - top) + j)
                red += (pixel >> 16) & 255
                green += (pixel >> 8) & 255
                blue += pixel & 255
            }
        }
        func mean(_ sum: Int) -> Int { (sum + n*n/2) / (n*n) }
        return (mean(red) << 16) | (mean(green) << 8) | mean(blue)
    }
    let (columns, rows) = phase.crop
    let sx = min(Double(columns + 2), max(3, 2.5 + (Double(x - left) + 0.5) * Double(columns) / Double(width)))
    let sy = min(Double(rows + 1), max(2, 1.5 + (Double(y - top) + 0.5) * Double(rows) / Double(height)))
    let i = Int(sx), j = Int(sy)
    let u = sx - Double(i), v = sy - Double(j)
    let a = rgb(i, j), b = rgb(i + 1, j), c = rgb(i, j + 1), d = rgb(i + 1, j + 1)
    var result = 0
    for shift in [0, 8, 16] {
        func component(_ pixel: Int) -> Double { Double((pixel >> shift) & 255) }
        let upper = (1 - u) * component(a) + u * component(b)
        let lower = (1 - u) * component(c) + u * component(d)
        result |= Int((1 - v) * upper + v * lower + 0.500000001) << shift
    }
    return result
}

func check(_ prefix: String) throws -> Int {
    var frames = 0, total = 0
    for bits in [16, 32] {
        for format in ["YUY2", "UYVY"] {
            for chain in [false, true] {
                for phase in Phase.allCases where chain || phase != .flip {
                    frames += 1
                    let path = prefix + String(format: "v%02d.png", frames)
                    let rgba = try readFrame(path)
                    var errors = 0
                    for y in 0..<480 {
                        for x in 0..<640 {
                            let pos = (640 * y + x) * 4
                            let actual = (Int(rgba[pos]) << 16) | (Int(rgba[pos+1]) << 8) | Int(rgba[pos+2])
                            let expected = reference(x, y, phase, chain)
                            if actual == expected { continue }
                            if errors == 0 {
                                print(path, bits, format, chain ? 2 : 1, phase.rawValue, x, y,
                                      String(format: "expected %06X received %06X", expected, actual))
                            }
                            errors += 1
                        }
                    }
                    if errors != 0 { print("\(errors) different pixels") }
                    total += errors
                }
            }
        }
    }
    print("\(frames) frames, \(total) different pixels of \(frames * 640 * 480)")
    return total
}

do {
    guard CommandLine.arguments.count == 2 else { throw InputError("Pass the path prefix before v01.png") }
    if try check(CommandLine.arguments[1]) != 0 { exit(1) }
} catch {
    print(error)
    exit(2)
}
