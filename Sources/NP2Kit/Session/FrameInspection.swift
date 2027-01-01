// Copyright (c) 2027 shunnag. MIT licence (see LICENSE).

/// A single published picture, independent of any window or presentation.
/// No image data or fingerprint leaves the frame store.
public struct FrameInspection: Equatable, Sendable {
    public enum Content: Sendable {
        case black
        case borderOnly
        case nonBlack
    }

    public let sequence: UInt64
    public let width: Int
    public let height: Int
    public let content: Content
}

extension FrameStore {
    /// Scan only on request. Reading a picture must not consume a pending
    /// presentation, count as a publication or enable continuous tracing.
    public func inspectLatestFrame() -> FrameInspection? {
        withStoredFrame(newerThan: 0) { frame, _ in
            let w = frame.width, h = frame.height, stride = frame.bytesPerRow
            let content: FrameInspection.Content
            if FrameBlackness.isBlack(width: w, height: h, bytesPerRow: stride, pixels: frame.pixels) {
                content = .black
            } else if w > 2, h > 2, FrameBlackness.isBlack(
                width: w - 2, height: h - 2, bytesPerRow: stride,
                pixels: UnsafeRawBufferPointer(rebasing: frame.pixels[(stride + 4)...])) {
                // A full-screen fade can leave colour on the outside edge.
                content = .borderOnly
            } else {
                content = .nonBlack
            }
            return FrameInspection(sequence: frame.sequence, width: w, height: h, content: content)
        }
    }
}
