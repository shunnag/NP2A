// Copyright (c) 2027 shunnag. MIT licence (see LICENSE).

import Metal
import Testing
@testable import NP2Kit

struct FrameInspectionTests {
    @Test(arguments: [false, true])
    func classifiesOnlyVisibleRGB(_ trace: Bool) {
        let store = FrameStore(countBlackFrames: trace)
        #expect(store.inspectLatestFrame() == nil)
        var sequence: UInt64 = 0
        for (w, h) in [(1, 1), (2, 5), (5, 2), (3, 3), (4, 6), (7, 5)] {
            let stride = 4 * w + 9
            var bytes = [UInt8](repeating: 255, count: stride * h - 9)
            for y in 0..<h {
                for x in 0..<w {
                    for c in 0..<3 { bytes[y * stride + 4 * x + c] = 0 }
                }
            }
            func check(_ content: FrameInspection.Content) {
                bytes.withUnsafeBytes { store.publish(width: w, height: h, bytesPerRow: stride, pixels: $0) }
                sequence += 1
                let expected = FrameInspection(sequence: sequence, width: w, height: h, content: content)
                #expect(store.inspectLatestFrame() == expected)
                #expect(store.inspectLatestFrame() == expected)
                #expect(store.sequence == sequence)
            }
            check(.black)
            for y in 0..<h {
                for x in 0..<w {
                    let i = y * stride + 4 * x + (x + y) % 3
                    bytes[i] = 1
                    let edge = x == 0 || x == w - 1 || y == 0 || y == h - 1
                    check(w > 2 && h > 2 && edge ? .borderOnly : .nonBlack)
                    bytes[i] = 0
                }
            }
        }
        #expect(store.publicationCounts.black == (trace ? 6 : nil))
    }

    @MainActor
    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func inspectionLeavesTheFrameAvailableToMetal() throws {
        let store = FrameStore(countBlackFrames: false)
        let renderer = try MetalScreenRenderer(frameStore: store)
        var bytes = [UInt8](repeating: 0, count: 640 * 4 * 3)
        bytes[0] = 255
        for expected in [FrameInspection.Content.borderOnly, .nonBlack] {
            bytes.withUnsafeBytes { store.publish(width: 640, height: 3, bytesPerRow: 640 * 4, pixels: $0) }
            let stats = renderer.statistics
            #expect(store.inspectLatestFrame()?.content == expected)
            #expect(renderer.statistics == stats)
            #expect(renderer.uploadIfNeeded())
            #expect(renderer.uploadCount == stats.uploads + 1)
            // The same texture stays drawable without another upload.
            #expect(renderer.uploadIfNeeded())
            #expect(renderer.uploadCount == stats.uploads + 1)
            bytes[640 * 4 + 4] = 1
        }
    }
}
