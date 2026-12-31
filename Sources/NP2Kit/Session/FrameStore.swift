//
// FrameStore.swift: hand-over of the most recent frame from the emulation
// thread to the presentation.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Foundation
import Synchronization

/// Borrowed until the next core frame. Keep the two boards contiguous in
/// the shared copy, so that the GPU can weave rows and expand RGB in one pass.
struct RGB565Planes {
    let primary: UnsafePointer<UInt16>
    let odd: UnsafePointer<UInt16>?
    let pitch: Int

    func copyPacked(width: Int, height: Int, to dest: UnsafeMutableRawBufferPointer) {
        func copy(_ base: UnsafePointer<UInt16>, first: Int, count: Int) {
            guard count > 0, let start = dest.baseAddress else { return }
            let target = start + first * width * 2
            if pitch == width {
                target.copyMemory(from: base, byteCount: count * width * 2)
            } else {
                for row in 0..<count {
                    (target + row * width * 2).copyMemory(from: base + row * pitch, byteCount: width * 2)
                }
            }
        }
        let rows = odd == nil ? height : (height + 1) / 2
        copy(primary, first: 0, count: rows)
        if let odd { copy(odd, first: rows, count: height - rows) }
    }

    /// Screenshots, CPU-only sessions and temporary pool exhaustion.
    func expand(width: Int, height: Int, into bytes: inout [UInt8]) {
        let count = width * height * 4
        if bytes.count < count { bytes = [UInt8](repeating: 0, count: count) }
        bytes.withUnsafeMutableBytes { (raw: UnsafeMutableRawBufferPointer) in
            let dest = raw.bindMemory(to: UInt32.self)
            for y in 0..<height {
                let plane = y & 1 == 1 ? odd ?? primary : primary
                let line = plane + (odd == nil ? y : y / 2) * pitch
                for x in 0..<width {
                    let pixel = UInt32(line[x])
                    let r = pixel >> 11, g = (pixel >> 5) & 63, b = pixel & 31
                    let red = (r << 3) | (r >> 2)
                    let green = (g << 2) | (g >> 4)
                    let blue = (b << 3) | (b >> 2)
                    dest[y * width + x] = (red << 16) | (green << 8) | blue
                }
            }
        }
    }
}

/// A read-only view of a stored frame, valid only inside the closure that
/// receives it.
public struct FrameView {
    public let width: Int
    public let height: Int
    public let bytesPerRow: Int
    /// Increases with every published frame.
    public let sequence: UInt64
    /// Optional identifier for one timed, rendered page. Snapshot under
    /// the same lock as the pixels, never sample it from a later frame.
    let renderID: UInt64
    /// Pixels: 32 bits each, bytes B, G, R, X (X undefined).
    public let pixels: UnsafeRawBufferPointer
}

/// Optional per-thread timestamps for the signed playback test. This
/// object is never retained by the store or shared with the renderer.
final class FrameWriteTrace {
    struct Times {
        var start, acquired, released, scanned, logged: UInt64?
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
                        sizeChanged: Bool, flipped: Bool = false, trace: FrameWriteTrace? = nil) {
        // A flip supersedes any throttled copy. A clean resize still
        // informs the session but needs no second upload of those pixels.
        if flipped {
            lastCopy = now
            pending = false
            if !frame.isDirty { return }
        }
        guard pending || frame.isDirty || sizeChanged || lastCopy == nil else { return }
        if mode != .normal, !sizeChanged, let lastCopy, now &- lastCopy < 8_000_000 {
            pending = true
            return
        }
        publish(frame, at: now, trace: trace)
    }

    mutating func publish(_ frame: EmulatorCore.Framebuffer, at now: UInt64, trace: FrameWriteTrace? = nil) {
        store.publish(frame, trace: trace)
        lastCopy = now
        pending = false
    }
}

/// Optional headless playback diagnostic. Ignore alpha, row padding and
/// invisible pixels. The caller validates the row spans before publishing.
/// No pixel values or window content are written to the timing stream.
enum FrameBlackness {
    // A multisampled quad starting at (0,0) can leave colour on the
    // outer row or column. Diagnose that separately from a black frame.
    // If no interior exists, keep the exact whole-frame result.
    static func isBlack(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer,
                        interior: Bool = false) -> Bool {
        let edge = interior && width > 2 && height > 2 ? 1 : 0
        let columns = width - 2 * edge
        for y in edge..<(height - edge) {
            var i = y * bytesPerRow + 4 * edge
            for _ in 0..<(columns / 2) {
                if pixels.loadUnaligned(fromByteOffset: i, as: UInt64.self) & 0x00ff_ffff_00ff_ffff != 0 { return false }
                i += 8
            }
            if !columns.isMultiple(of: 2) && pixels.loadUnaligned(fromByteOffset: i, as: UInt32.self) & 0x00ff_ffff != 0 {
                return false
            }
        }
        return true
    }

    static func isBlack(width: Int, height: Int, native: RGB565Planes, interior: Bool = false) -> Bool {
        let edge = interior && width > 2 && height > 2 ? 1 : 0
        for y in edge..<(height - edge) {
            let page = y.isMultiple(of: 2) ? native.primary : native.odd ?? native.primary
            let row = page + (native.odd == nil ? y : y / 2) * native.pitch
            for x in edge..<(width - edge) where row[x] != 0 { return false }
        }
        return true
    }

    static func record(_ sequence: UInt64, time: UInt64, width: Int, height: Int,
                       flip: Bool, renderID: UInt64, black: Bool, interior: Bool) {
        let event = "RS-Frame seq=\(sequence) ns=\(time) width=\(width) height=\(height) " +
            "flip=\(flip ? 1 : 0) render=\(renderID) black=\(black ? 1 : 0) interior=\(interior ? 1 : 0)\n"
        FileHandle.standardError.write(Data(event.utf8))
    }
}

/// Holds a copy of the most recent completed frame.
///
/// The facade's framebuffer pointer is only valid until the next
/// np2a_run_frame(). Copy each changed picture once, directly into memory
/// shared with the renderer when available. A renderer can retain a shared
/// frame past the lock. Other readers use the pixels only under the lock.
public final class FrameStore: Sendable {
    // A page can be replaced before the next refresh, even by an
    // ordinary GDI update. Pin just that shared texture, never guest RAM.
    private struct PreviousPage: Sendable {
        let frame: MetalFrame
        let width: Int
        let height: Int
        let renderID: UInt64
        let sequence: UInt64
        let after: UInt64
        let deadline: ContinuousClock.Instant
        var desktopGrace: Duration
        var expiration: ContinuousClock.Instant { deadline + desktopGrace }
    }

    /// Native pixels at a timed flip, before a later desktop update
    /// can replace them. Encode only once the emulation has stopped.
    public struct SceneSnapshot: Sendable {
        public let renderID: UInt64
        public let sceneEnds: UInt64
        let width: Int
        let height: Int
        let pixels: Data

        public func pngData() -> Data? {
            FrameImage.makeImage(width: width, height: height, bytesPerRow: width * 4,
                                 data: pixels).flatMap(FrameImage.pngData)
        }
    }

    private struct Storage {
        var width = 0
        var height = 0
        var bytesPerRow = 0
        var sequence: UInt64 = 0
        var black: UInt64 = 0
        var flips: UInt64 = 0
        var captureAfter: UInt64?
        var sceneShots: [SceneSnapshot] = []
        var renderID: UInt64 = 0
        // One nominal 60 Hz interval from publication. A renderer
        // waking from a long pause must not flash an old page.
        var hold: Duration = .nanoseconds(16_666_667)
        // A GDI copy can arrive on either side of the game frame.
        // Allow one more interval for a delayed display link only
        // until another flip arrives. No copy renews either limit.
        var desktopGrace: Duration = .nanoseconds(16_666_667)
        var deadline: ContinuousClock.Instant?
        var supplied: UInt64 = 0
        var previous: PreviousPage?
        var pixels: [UInt8] = []
        var pool: MetalFramePool?
        var shared: MetalFrame?
        var packedPool: MetalFramePool?
        var packed: MetalFrame?
        var interleaved = false
        var expanded = false

        // A screen mode change can switch straight from an XRGB flip
        // to a packed RGB565 desktop. Keep the previous texture under
        // the same rule whichever format the next publisher uses.
        mutating func beginPublication(flip: Bool = false) {
            // A desktop copy can occur on either side of a flip between
            // refreshes. Remember which refresh missed the page instead of
            // assuming that the flip was the very next publication.
            if flip { previous?.desktopGrace = .zero }
            if let page = previous, page.after != supplied || .now >= page.expiration {
                previous = nil
            }
            let grace: Duration = flip ? .zero : desktopGrace
            if previous == nil, let deadline, sequence != supplied, let shared, .now < deadline + grace {
                previous = PreviousPage(frame: shared, width: width, height: height, renderID: renderID,
                                        sequence: sequence, after: supplied, deadline: deadline, desktopGrace: grace)
            }
            deadline = nil
            shared = nil
            packed = nil
        }

        func briefFlip(after last: UInt64, presenting: Bool) -> PreviousPage? {
            guard presenting, let previous, previous.after == last,
                  .now < previous.expiration else { return nil }
            return previous
        }
    }

    private let traceBlack = ProcessInfo.processInfo.environment["NP2A_RS_FRAME_BLACK"] == "1"
    private let countBlackFrames: Bool
    private let storage: Mutex<Storage>

    public convenience init() {
        self.init(countBlackFrames: ProcessInfo.processInfo.environment["NP2A_TRACE_BLACK_FRAMES"] == "1")
    }

    init(countBlackFrames: Bool) {
        self.countBlackFrames = countBlackFrames
        storage = Mutex(Storage())
    }

    init(flipHold: Duration, desktopGrace: Duration = .zero) {
        countBlackFrames = false
        storage = Mutex(Storage(hold: flipHold, desktopGrace: desktopGrace))
    }

    /// Both counters cover the same publications. Black is nil unless
    /// scanning was enabled when the store was created.
    public var publicationCounts: (total: UInt64, black: UInt64?) {
        storage.withLock { ($0.sequence, countBlackFrames ? $0.black : nil) }
    }

    func enableSharing(_ pool: MetalFramePool) {
        storage.withLock { s in
            if s.pool == nil {
                s.pool = pool
                s.packedPool = pool.rgb565Pool()
            }
        }
    }

    /// Sequence number of the latest frame (0: none yet).
    public var sequence: UInt64 { storage.withLock { $0.sequence } }

    /// RS-GPU page flips copied into the store. The display can refresh
    /// less often. Do not count this as a renderer upload or a new 3D draw.
    public var flips: UInt64 { storage.withLock { $0.flips } }

    /// Self-test only. Start before a fresh timing trace. Save the
    /// first eight flips with multiple EndScene calls since the last
    /// timed frame, up to 1024x768 each (24 MiB total).
    public func beginSceneSnapshots() {
        storage.withLock {
            $0.sceneShots = []
            $0.captureAfter = 0
        }
    }

    public func endSceneSnapshots() -> [SceneSnapshot] {
        storage.withLock { s in
            let result = s.sceneShots
            s.sceneShots = []
            s.captureAfter = nil
            return result
        }
    }

    /// Size of the latest frame in pixels (0 x 0: none yet).
    public var size: (width: Int, height: Int) {
        storage.withLock { ($0.width, $0.height) }
    }

    /// Both the normal and throttled paths must honour the borrowed plane format.
    func publish(_ frame: EmulatorCore.Framebuffer, trace: FrameWriteTrace? = nil) {
        if let native = frame.native {
            publish(width: frame.width, height: frame.height, native: native, trace: trace)
        } else {
            publish(width: frame.width, height: frame.height,
                    bytesPerRow: frame.bytesPerRow, pixels: frame.pixels, trace: trace)
        }
    }

    /// Stores a copy of a frame. Called on the emulation thread.
    func publish(width: Int, height: Int, bytesPerRow: Int, pixels: UnsafeRawBufferPointer,
                 flip: Bool = false, renderID: UInt64 = 0, sceneEnds: UInt64 = 0,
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
        // Scan outside the renderer lock and commit both counts together.
        let countedBlack = countBlackFrames ? FrameBlackness.isBlack(
            width: width, height: height, bytesPerRow: bytesPerRow, pixels: pixels) : nil
        trace?.times.start = DispatchTime.now().uptimeNanoseconds
        let published = storage.withLock { s in
            trace?.times.acquired = DispatchTime.now().uptimeNanoseconds
            s.beginPublication(flip: flip)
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
            if flip {
                s.flips &+= 1
                if renderID != 0, let last = s.captureAfter {
                    s.captureAfter = sceneEnds
                    if sceneEnds > last, sceneEnds - last > 1, s.sceneShots.count < 8,
                       width <= 1024, height <= 768 {
                        var data = Data(count: needed)
                        data.withUnsafeMutableBytes { copy(to: $0) }
                        s.sceneShots.append(SceneSnapshot(renderID: renderID, sceneEnds: sceneEnds,
                                                          width: width, height: height, pixels: data))
                    }
                }
                if s.shared != nil { s.deadline = .now + s.hold }
            }
            s.renderID = flip ? renderID : 0
            s.sequence &+= 1
            if countedBlack == true { s.black &+= 1 }
            return s.sequence
        }
        trace?.times.released = DispatchTime.now().uptimeNanoseconds
        // The emulation thread still owns this source. Do not hold
        // the renderer lock during an optional scan or log write.
        if traceBlack {
            let time = DispatchTime.now().uptimeNanoseconds
            let black = countedBlack ?? FrameBlackness.isBlack(
                width: width, height: height, bytesPerRow: bytesPerRow, pixels: pixels)
            let interior = black || FrameBlackness.isBlack(
                width: width, height: height, bytesPerRow: bytesPerRow, pixels: pixels, interior: true)
            trace?.times.scanned = DispatchTime.now().uptimeNanoseconds
            FrameBlackness.record(published, time: time, width: width, height: height,
                                  flip: flip, renderID: flip ? renderID : 0, black: black, interior: interior)
            trace?.times.logged = DispatchTime.now().uptimeNanoseconds
        }
    }

    func publish(width: Int, height: Int, native: RGB565Planes, trace: FrameWriteTrace? = nil) {
        guard (1...1024).contains(width), (1...768).contains(height),
              (width...1024).contains(native.pitch) else { return }
        let countedBlack = countBlackFrames ? FrameBlackness.isBlack(
            width: width, height: height, native: native) : nil
        trace?.times.start = DispatchTime.now().uptimeNanoseconds
        let published = storage.withLock { s in
            trace?.times.acquired = DispatchTime.now().uptimeNanoseconds
            s.beginPublication()
            s.packed = s.packedPool?.write(width: width, height: height) { dest in
                native.copyPacked(width: width, height: height, to: dest)
            }
            s.expanded = false
            if s.packed == nil {
                native.expand(width: width, height: height, into: &s.pixels)
            }
            s.interleaved = native.odd != nil
            s.renderID = 0
            s.width = width
            s.height = height
            s.bytesPerRow = width * 4
            s.sequence &+= 1
            if countedBlack == true { s.black &+= 1 }
            return s.sequence
        }
        trace?.times.released = DispatchTime.now().uptimeNanoseconds
        if traceBlack {
            let time = DispatchTime.now().uptimeNanoseconds
            let black = countedBlack ?? FrameBlackness.isBlack(
                width: width, height: height, native: native)
            let interior = black || FrameBlackness.isBlack(
                width: width, height: height, native: native, interior: true)
            trace?.times.scanned = DispatchTime.now().uptimeNanoseconds
            FrameBlackness.record(published, time: time, width: width, height: height,
                                  flip: false, renderID: 0, black: black, interior: interior)
            trace?.times.logged = DispatchTime.now().uptimeNanoseconds
        }
    }

    func packedFrame(newerThan sequence: UInt64, presenting: Bool = false)
        -> (frame: MetalFrame, interleaved: Bool, sequence: UInt64)? {
        storage.withLock { s in
            guard s.sequence != sequence, let packed = s.packed,
                  s.briefFlip(after: sequence, presenting: presenting) == nil else { return nil }
            if presenting { s.supplied = s.sequence }
            return (packed, s.interleaved, s.sequence)
        }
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

    func withStoredFrame<Result: Sendable>(newerThan sequence: UInt64, presenting: Bool = false,
                                            _ body: (FrameView, MetalFrame?) -> Result) -> Result? {
        storage.withLock { s -> Result? in
            guard s.sequence != 0, s.sequence != sequence, s.width > 0 else { return nil }
            // Only the refresh following the one that missed this flip
            // can take it. A delayed renderer catches up to the latest frame.
            // Snapshots and hashes always use the newest publication.
            if let page = s.briefFlip(after: sequence, presenting: presenting),
               let pixels = page.frame.pixels {
                s.supplied = page.sequence
                let size = page.width * page.height * 4
                return body(FrameView(width: page.width, height: page.height, bytesPerRow: page.width * 4,
                                      sequence: page.sequence, renderID: page.renderID,
                                      pixels: UnsafeRawBufferPointer(rebasing: pixels.prefix(size))), page.frame)
            }
            if presenting { s.supplied = s.sequence }
            if !s.expanded, let pixels = s.packed?.pixels, let start = pixels.baseAddress {
                let first = start.assumingMemoryBound(to: UInt16.self)
                let odd = s.interleaved ? first + ((s.height + 1) / 2) * s.width : nil
                let planes = RGB565Planes(primary: first, odd: odd, pitch: s.width)
                planes.expand(width: s.width, height: s.height, into: &s.pixels)
                s.expanded = true
            }
            func read(_ pixels: UnsafeRawBufferPointer) -> Result {
                let visible = UnsafeRawBufferPointer(rebasing: pixels.prefix(s.bytesPerRow * s.height))
                return body(FrameView(width: s.width, height: s.height, bytesPerRow: s.bytesPerRow,
                                      sequence: s.sequence, renderID: s.renderID, pixels: visible), s.shared)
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
