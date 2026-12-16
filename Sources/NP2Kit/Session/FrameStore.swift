//
// FrameStore.swift: hand-over of the most recent frame from the emulation
// thread to the presentation.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Foundation
import Synchronization

/// A read-only view of a stored frame, valid only inside the closure that
/// receives it.
public struct FrameView {
    public let width: Int
    public let height: Int
    public let bytesPerRow: Int
    /// Increases with every published frame.
    public let sequence: UInt64
    /// Pixels: 32 bits each, bytes B, G, R, X (X undefined).
    public let pixels: UnsafeRawBufferPointer
}

/// Holds a copy of the most recent completed frame.
///
/// The facade's framebuffer pointer is only valid until the next
/// np2a_run_frame(), so the emulation thread copies each new frame in here
/// (about 1 MB, well under a millisecond) and readers (the renderer on the
/// display link, screenshots) read the copy under the same lock. The lock is
/// held only for the copy or the texture upload, never across a frame, so
/// neither side waits for long. The pixel buffer is reused; it is only
/// reallocated when the screen size grows.
public final class FrameStore: Sendable {
    struct Storage {
        var width = 0
        var height = 0
        var bytesPerRow = 0
        var sequence: UInt64 = 0
        var pixels: [UInt8] = []
    }

    private let storage = Mutex(Storage())

    public init() {}

    /// Sequence number of the latest frame (0: none yet).
    public var sequence: UInt64 { storage.withLock { $0.sequence } }

    /// Size of the latest frame in pixels (0 x 0: none yet).
    public var size: (width: Int, height: Int) {
        storage.withLock { ($0.width, $0.height) }
    }

    /// Stores a copy of a frame. Called on the emulation thread.
    func publish(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer) {
        let rowBytes = width * 4
        guard width > 0, height > 0, bytesPerRow >= rowBytes, pixels.count >= bytesPerRow * (height - 1) + rowBytes else {
            return
        }
        storage.withLock { s in
            let needed = rowBytes * height
            if s.pixels.count < needed {
                s.pixels = [UInt8](repeating: 0, count: needed)
            }
            s.pixels.withUnsafeMutableBytes { dst in
                if bytesPerRow == rowBytes {
                    dst.baseAddress!.copyMemory(from: pixels.baseAddress!, byteCount: needed)
                } else {
                    for y in 0..<height {
                        (dst.baseAddress! + y * rowBytes).copyMemory(
                            from: pixels.baseAddress! + y * bytesPerRow, byteCount: rowBytes)
                    }
                }
            }
            s.width = width
            s.height = height
            s.bytesPerRow = rowBytes
            s.sequence &+= 1
        }
    }

    /// Calls body with the latest frame if its sequence number differs from
    /// `sequence` and returns the frame's sequence number; returns nil (and
    /// does not call body) if there is no newer frame. body runs under the
    /// store's lock: keep it short (a texture upload).
    @discardableResult
    public func withFrame(newerThan sequence: UInt64, _ body: (FrameView) -> Void) -> UInt64? {
        storage.withLock { s -> UInt64? in
            guard s.sequence != 0, s.sequence != sequence, s.width > 0 else { return nil }
            s.pixels.withUnsafeBytes { raw in
                body(FrameView(width: s.width, height: s.height, bytesPerRow: s.bytesPerRow,
                               sequence: s.sequence, pixels: raw))
            }
            return s.sequence
        }
    }

    /// A copy of the latest frame as an opaque sRGB image at its native size.
    public func makeCGImage() -> CGImage? {
        let copy: (width: Int, height: Int, bytesPerRow: Int, data: Data)? = storage.withLock { s in
            guard s.sequence != 0, s.width > 0 else { return nil }
            return (s.width, s.height, s.bytesPerRow, Data(s.pixels.prefix(s.bytesPerRow * s.height)))
        }
        guard let copy else { return nil }
        return FrameImage.makeImage(width: copy.width, height: copy.height,
                                    bytesPerRow: copy.bytesPerRow, data: copy.data)
    }

    /// A 64-bit hash of the latest frame's visible pixels (0 if none).
    public func contentHash() -> UInt64 {
        storage.withLock { s in
            guard s.sequence != 0 else { return 0 }
            return s.pixels.withUnsafeBytes { raw in
                FrameImage.contentHash(width: s.width, height: s.height, bytesPerRow: s.bytesPerRow, pixels: raw)
            }
        }
    }
}
