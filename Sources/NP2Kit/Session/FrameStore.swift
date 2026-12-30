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

/// Optional per-thread timestamps for the signed playback test. This
/// object is never retained by the store or shared with the renderer.
final class FrameWriteTrace {
    struct Times {
        var start, acquired, released: UInt64?
    }

    var times = Times()
}

/// Used only on the emulation thread. Reading a core frame consumes its
/// dirty flag, even when throttling prevents a copy. Retain that obligation
/// until the next copy, never the borrowed pixels or an intermediate frame.
struct FramePublisher {
    let store: FrameStore
    private var lastCopy: UInt64?
    private(set) var pending = false

    init(_ store: FrameStore) { self.store = store }

    mutating func offer(_ frame: EmulatorCore.Framebuffer, mode: SpeedMode, at now: UInt64,
                        sizeChanged: Bool, trace: FrameWriteTrace? = nil) {
        guard pending || frame.isDirty || sizeChanged || lastCopy == nil else { return }
        if mode != .normal, !sizeChanged, let lastCopy, now &- lastCopy < 8_000_000 {
            pending = true
            return
        }
        publish(frame, at: now, trace: trace)
    }

    mutating func publish(_ frame: EmulatorCore.Framebuffer, at now: UInt64, trace: FrameWriteTrace? = nil) {
        store.publish(width: frame.width, height: frame.height,
                      bytesPerRow: frame.bytesPerRow, pixels: frame.pixels, trace: trace)
        lastCopy = now
        pending = false
    }
}

/// Optional headless playback diagnostic. Ignore alpha, row padding and
/// invisible pixels. The caller validates the row spans before publishing.
/// No pixel values or window content are written to the timing stream.
enum FrameBlackness {
    static func isBlack(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer) -> Bool {
        for y in 0..<height {
            var i = y * bytesPerRow
            for _ in 0..<(width / 2) {
                if pixels.loadUnaligned(fromByteOffset: i, as: UInt64.self) & 0x00ff_ffff_00ff_ffff != 0 { return false }
                i += 8
            }
            if !width.isMultiple(of: 2) && pixels.loadUnaligned(fromByteOffset: i, as: UInt32.self) & 0x00ff_ffff != 0 {
                return false
            }
        }
        return true
    }
}

/// Holds a copy of the most recent completed frame.
///
/// The facade's framebuffer pointer is only valid until the next
/// np2a_run_frame(). Copy each changed picture once, directly into memory
/// shared with the renderer when available. A renderer can retain a shared
/// frame past the lock. Other readers use the pixels only under the lock.
public final class FrameStore: Sendable {
    private struct Storage {
        var width = 0
        var height = 0
        var bytesPerRow = 0
        var sequence: UInt64 = 0
        var black: UInt64 = 0
        var pixels: [UInt8] = []
        var pool: MetalFramePool?
        var shared: MetalFrame?
    }

    private let storage = Mutex(Storage())

    private let countBlackFrames: Bool

    public init() {
        countBlackFrames = ProcessInfo.processInfo.environment["NP2A_TRACE_BLACK_FRAMES"] == "1"
    }

    init(countBlackFrames: Bool) { self.countBlackFrames = countBlackFrames }

    /// Both counters cover the same publications. Black is nil unless
    /// scanning was enabled when the store was created.
    public var publicationCounts: (total: UInt64, black: UInt64?) {
        storage.withLock { ($0.sequence, countBlackFrames ? $0.black : nil) }
    }

    func enableSharing(_ pool: MetalFramePool) {
        storage.withLock { s in
            if s.pool == nil { s.pool = pool }
        }
    }

    /// Sequence number of the latest frame (0: none yet).
    public var sequence: UInt64 { storage.withLock { $0.sequence } }

    /// Size of the latest frame in pixels (0 x 0: none yet).
    public var size: (width: Int, height: Int) {
        storage.withLock { ($0.width, $0.height) }
    }

    /// Stores a copy of a frame. Called on the emulation thread.
    func publish(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer,
                 trace: FrameWriteTrace? = nil) {
        guard width > 0, height > 0, width <= Int.max / 4 else { return }
        let rowBytes = width * 4
        guard bytesPerRow >= rowBytes, pixels.count >= rowBytes,
              height - 1 <= (pixels.count - rowBytes) / bytesPerRow else { return }
        let needed = rowBytes * height
        func copy(to dst: UnsafeMutableRawBufferPointer) {
            if bytesPerRow == rowBytes {
                dst.baseAddress!.copyMemory(from: pixels.baseAddress!, byteCount: needed)
            } else {
                for y in 0..<height {
                    (dst.baseAddress! + y * rowBytes).copyMemory(
                        from: pixels.baseAddress! + y * bytesPerRow, byteCount: rowBytes)
                }
            }
        }
        // Inspect the valid source while it is borrowed, outside the lock.
        let black = countBlackFrames && FrameBlackness.isBlack(
            width: width, height: height, bytesPerRow: bytesPerRow, pixels: pixels)
        trace?.times.start = DispatchTime.now().uptimeNanoseconds
        storage.withLock { s in
            trace?.times.acquired = DispatchTime.now().uptimeNanoseconds
            // Unobserved frames can be reused immediately. A reader or
            // command buffer still holding the old frame keeps it busy.
            s.shared = nil
            s.shared = s.pool?.write(width: width, height: height, copy)
            if s.shared == nil {
                if s.pixels.count < needed {
                    s.pixels = [UInt8](repeating: 0, count: needed)
                }
                s.pixels.withUnsafeMutableBytes { copy(to: $0) }
            }
            s.width = width
            s.height = height
            s.bytesPerRow = rowBytes
            s.sequence &+= 1
            if black { s.black &+= 1 }
        }
        trace?.times.released = DispatchTime.now().uptimeNanoseconds
    }

    /// Calls body with the latest frame if its sequence number differs from
    /// `sequence` and returns the frame's sequence number; returns nil (and
    /// does not call body) if there is no newer frame. body runs under the
    /// store's lock: keep it short (a texture upload).
    @discardableResult
    public func withFrame(newerThan sequence: UInt64, _ body: (FrameView) -> Void) -> UInt64? {
        withStoredFrame(newerThan: sequence) { frame, _ in
            body(frame)
            return frame.sequence
        }
    }

    func withStoredFrame<Result: Sendable>(newerThan sequence: UInt64,
                                            _ body: (FrameView, MetalFrame?) -> Result) -> Result? {
        storage.withLock { s -> Result? in
            guard s.sequence != 0, s.sequence != sequence, s.width > 0 else { return nil }
            func read(_ pixels: UnsafeRawBufferPointer) -> Result {
                let visible = UnsafeRawBufferPointer(rebasing: pixels.prefix(s.bytesPerRow * s.height))
                return body(FrameView(width: s.width, height: s.height, bytesPerRow: s.bytesPerRow,
                                      sequence: s.sequence, pixels: visible), s.shared)
            }
            if let pixels = s.shared?.pixels { return read(pixels) }
            return s.pixels.withUnsafeBytes { read($0) }
        }
    }

    /// A copy of the latest frame as an opaque sRGB image at its native size.
    public func makeCGImage() -> CGImage? {
        let copy = withStoredFrame(newerThan: 0) { frame, _ in
            (width: frame.width, height: frame.height, bytesPerRow: frame.bytesPerRow,
             data: Data(frame.pixels))
        }
        guard let copy else { return nil }
        return FrameImage.makeImage(width: copy.width, height: copy.height,
                                    bytesPerRow: copy.bytesPerRow, data: copy.data)
    }

    /// A 64-bit hash of the latest frame's visible pixels (0 if none).
    public func contentHash() -> UInt64 {
        withStoredFrame(newerThan: 0) { frame, _ in
            FrameImage.contentHash(width: frame.width, height: frame.height,
                                   bytesPerRow: frame.bytesPerRow, pixels: frame.pixels)
        } ?? 0
    }
}
