//
// FrameImage.swift: converting frames to CGImage and PNG.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Foundation
import ImageIO

/// Helpers for 32-bit B, G, R, X frames.
public enum FrameImage {
    /// An opaque sRGB image of the given pixels (copied).
    public static func makeImage(width: Int, height: Int, bytesPerRow: Int, data: Data) -> CGImage? {
        guard width > 0, height > 0, data.count >= bytesPerRow * height else { return nil }
        guard let provider = CGDataProvider(data: data as CFData) else { return nil }
        // B, G, R, X in memory: 32-bit little-endian with the unused byte first.
        let info = CGBitmapInfo(rawValue: CGBitmapInfo.byteOrder32Little.rawValue
            | CGImageAlphaInfo.noneSkipFirst.rawValue)
        return CGImage(
            width: width, height: height,
            bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: bytesPerRow,
            space: CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: info, provider: provider, decode: nil,
            shouldInterpolate: false, intent: .defaultIntent)
    }

    /// PNG encoding of an image.
    public static func pngData(_ image: CGImage) -> Data? {
        let output = NSMutableData()
        guard let destination = CGImageDestinationCreateWithData(output as CFMutableData, "public.png" as CFString, 1, nil) else {
            return nil
        }
        CGImageDestinationAddImage(destination, image, nil)
        guard CGImageDestinationFinalize(destination) else { return nil }
        return output as Data
    }

    /// A 64-bit FNV-1a style hash of the visible pixels (the unused byte of
    /// each pixel is ignored), for comparing frames.
    public static func contentHash(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer) -> UInt64 {
        var hash: UInt64 = 0xcbf2_9ce4_8422_2325
        let mask: UInt64 = 0x00ff_ffff_00ff_ffff
        let wordsPerRow = width / 2
        for y in 0..<height {
            let row = UnsafeRawBufferPointer(rebasing: pixels[(y * bytesPerRow)..<(y * bytesPerRow + width * 4)])
            for i in 0..<wordsPerRow {
                hash ^= row.loadUnaligned(fromByteOffset: i * 8, as: UInt64.self) & mask
                hash = hash &* 0x0000_0100_0000_01b3
            }
            if width % 2 != 0 {
                hash ^= UInt64(row.loadUnaligned(fromByteOffset: (width - 1) * 4, as: UInt32.self) & 0x00ff_ffff)
                hash = hash &* 0x0000_0100_0000_01b3
            }
        }
        return hash
    }
}

extension EmulatorCore.Framebuffer {
    /// A copy of the frame as an opaque 32-bit image.
    public func makeCGImage() -> CGImage? {
        FrameImage.makeImage(width: width, height: height, bytesPerRow: bytesPerRow,
                             data: Data(pixels.prefix(bytesPerRow * height)))
    }

    /// The frame encoded as PNG.
    public func pngData() -> Data? {
        makeCGImage().flatMap(FrameImage.pngData)
    }

    /// A 64-bit hash of the visible pixels, for comparing frames.
    public func contentHash() -> UInt64 {
        FrameImage.contentHash(width: width, height: height, bytesPerRow: bytesPerRow, pixels: pixels)
    }
}
