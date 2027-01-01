//
// RendererTests.swift: the renderer's per-refresh presentation path.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Metal
import MetalKit
import QuartzCore
import Testing
@testable import NP2Kit

@MainActor
struct RendererTests {
    @Test func sceneSnapshotsUseNativeFlipPixelsAndIgnoreLaterUpdates() throws {
        let store = FrameStore()
        func send(_ id: UInt64, _ ends: UInt64, _ byte: UInt8, flip: Bool = true) {
            let row: [UInt8] = [byte, 2, 3, 0, 99, 99, 99, 99]
            (row + row).withUnsafeBytes {
                store.publish(width: 1, height: 2, bytesPerRow: 8, pixels: $0, flip: flip,
                              renderID: id, sceneEnds: ends)
            }
        }
        send(1, 2, 3)
        #expect(store.endSceneSnapshots().isEmpty)
        store.beginSceneSnapshots()
        send(1, 2, 4)
        send(0, 0, 5)
        send(2, 3, 6)
        send(99, 20, 7, flip: false)
        send(3, 5, 8)
        send(4, 6, 9)
        let shots = store.endSceneSnapshots()
        #expect(shots.map(\.renderID) == [1, 3])
        #expect(shots.map(\.sceneEnds) == [2, 5])
        let first = try #require(shots.first)
        #expect(first.pixels == Data([4, 2, 3, 0, 4, 2, 3, 0]))
        #expect(first.pngData() != nil)
        #expect(shots.last?.pixels.first == 8)
        send(5, 8, 10)
        #expect(store.endSceneSnapshots().isEmpty)
        store.beginSceneSnapshots()
        for i: UInt64 in 1...12 { send(i, i*2, 11) }
        #expect(store.endSceneSnapshots().map(\.renderID) == Array(1...8))
    }

    @Test func aTimingIDBelongsToJustOneCompletedFlip() {
        let store = FrameStore()
        let pixels = [UInt8](repeating: 12, count: 4)
        for (flip, id) in [(true, UInt64(0x1_0000_0001)), (false, 99), (true, 0), (true, 2)] {
            pixels.withUnsafeBytes {
                store.publish(width: 1, height: 1, bytesPerRow: 4, pixels: $0, flip: flip, renderID: id)
            }
            let current = store.withStoredFrame(newerThan: 0) { frame, _ in frame.renderID }
            #expect(current == (flip ? id : 0))
        }
        #expect(store.flips == 3)
        _ = publish565(to: store, width: 4, height: 2, pitch: 4, sli: false)
        #expect(store.withStoredFrame(newerThan: 0) { frame, _ in frame.renderID } == 0)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func aBriefFlipSurvivesASequenceOfNewerPublications() throws {
        let store = FrameStore(flipHold: .seconds(60))
        let renderer = try MetalScreenRenderer(frameStore: store)
        func publish(_ value: UInt8, flip: Bool = true, width: Int = 640) {
            [UInt8](repeating: value, count: width * 32 * 4).withUnsafeBytes {
                store.publish(width: width, height: 32, bytesPerRow: width * 4, pixels: $0,
                              flip: flip, renderID: UInt64(value) + 100)
            }
        }
        func read(_ after: UInt64, _ presenting: Bool = true) -> [UInt64]? {
            store.withStoredFrame(newerThan: after, presenting: presenting) { frame, shared in
                [frame.sequence, frame.renderID, UInt64(frame.width),
                 UInt64(frame.pixels.count), UInt64(frame.pixels[0]), shared == nil ? 0 : 1]
            }
        }
        publish(1)
        publish(2, flip: false, width: 800)
        // A screenshot always sees the latest pixels. Neither the snapshot
        // nor an older reader consumes the renderer's page.
        // Give both sides the same concrete type. In an optimized test
        // Swift 6.4.4 can crash lowering an AnyHashable comparison here.
        let latest: [UInt64] = [2, 0, 800, 800 * 32 * 4, 2, 1]
        let held: [UInt64] = [1, 101, 640, 640 * 32 * 4, 1, 1]
        let snapshot = try #require(read(0, false))
        #expect(snapshot == latest)
        let first = try #require(read(0))
        #expect(first == held)
        let next = try #require(read(1))
        #expect(next == latest)
        #expect(read(2) == nil)
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.uploads == 2)
        #expect(renderer.statistics.framesNotShown == 0)

        publish(3)
        publish(4)
        publish(5)
        // Only the first and latest page of a short burst survive.
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.framesNotShown == 0)
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.framesNotShown == 1)
        #expect(read(5) == nil)
        publish(6, flip: false)
        publish(7, flip: false)
        #expect(read(5)?.first == 7)
        #expect(store.sequence == 7)
        #expect(store.flips == 4)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func ordinaryCopiesDoNotHideTheFirstUnseenFlip() throws {
        let store = FrameStore(flipHold: .seconds(60))
        let renderer = try MetalScreenRenderer(frameStore: store)
        func publish(_ value: UInt8, flip: Bool = false, id: UInt64 = 0) {
            [UInt8](repeating: value, count: 640 * 4).withUnsafeBytes {
                store.publish(width: 640, height: 1, bytesPerRow: 2560, pixels: $0,
                              flip: flip, renderID: id)
            }
        }
        func read(_ after: UInt64, presenting: Bool = true) -> [UInt64]? {
            store.withStoredFrame(newerThan: after, presenting: presenting) { view, _ in
                [view.sequence, view.renderID, UInt64(view.pixels[0])]
            }
        }

        publish(1)
        #expect(renderer.uploadIfNeeded(presenting: true))
        // An ordinary copy can precede the flip as well as replace it
        // before the display link fires (GTA2 on the Windows desktop).
        publish(2)
        publish(3, flip: true, id: 701)
        publish(4)
        let copied: [UInt64] = [4, 0, 4]
        let flipped: [UInt64] = [3, 701, 3]
        let snapshot = try #require(read(1, presenting: false))
        #expect(snapshot == copied)
        let page = try #require(read(1))
        #expect(page == flipped)
        let latest = try #require(read(3))
        #expect(latest == snapshot)
        #expect(read(4) == nil)

        // Timing IDs are optional. A second flip and a return to the
        // packed desktop cannot displace the first unseen page.
        publish(5)
        publish(6)
        publish(7, flip: true)
        publish(8, flip: true, id: 702)
        let desktop = publish565(to: store, width: 512, height: 8, pitch: 512, sli: false)
        // Diagnostics see the new desktop and leave the pending flip alone.
        #expect(store.inspectLatestFrame() == FrameInspection(sequence: 9, width: 512, height: 8, content: .nonBlack))
        #expect(store.packedFrame(newerThan: 4, presenting: true) == nil)
        let untimed: [UInt64] = [7, 0, 7]
        let first = try #require(read(4))
        #expect(first == untimed)
        #expect(store.packedFrame(newerThan: 7, presenting: true)?.sequence == 9)
        let current = store.withStoredFrame(newerThan: 0) { view, _ in Data(view.pixels) }
        #expect(current == desktop)
        #expect(store.flips == 3)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func lastFlipSurvivesReturnToPackedDesktop() throws {
        let store = FrameStore(flipHold: .seconds(60))
        let renderer = try MetalScreenRenderer(frameStore: store)
        [UInt8](repeating: 42, count: 1024 * 4 * 32).withUnsafeBytes {
            store.publish(width: 1024, height: 32, bytesPerRow: 4096, pixels: $0, flip: true, renderID: 21)
        }
        let desktop = publish565(to: store, width: 512, height: 24, pitch: 512, sli: false)
        #expect(store.packedFrame(newerThan: 0)?.sequence == 2)
        #expect(store.packedFrame(newerThan: 0, presenting: true) == nil)
        let first = store.withStoredFrame(newerThan: 0, presenting: true) { view, _ in
            [view.sequence, view.renderID, UInt64(view.width), UInt64(view.pixels[0])]
        }
        let shown = try #require(first)
        let expected: [UInt64] = [1, 21, 1024, 42]
        #expect(shown == expected)
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.sharedFrames == 1)
        #expect(renderer.statistics.rgb565Frames == 0)
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.rgb565Frames == 1)
        #expect(renderer.statistics.framesNotShown == 0)
        let current = store.withStoredFrame(newerThan: 0) { view, _ in Data(view.pixels) }
        #expect(current == desktop)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func lateRefreshPrefersAnUnseenFlipOnlyOverDesktopCopies() throws {
        // Simulate a late refresh without sleeping or relying on a
        // particular display. The regular flip deadline has expired.
        let store = FrameStore(flipHold: .zero, desktopGrace: .seconds(60))
        let renderer = try MetalScreenRenderer(frameStore: store)
        func publish(_ value: UInt8, flip: Bool) {
            [UInt8](repeating: value, count: 640 * 4).withUnsafeBytes {
                store.publish(width: 640, height: 1, bytesPerRow: 2560, pixels: $0, flip: flip)
            }
        }
        func read(_ last: UInt64, presenting: Bool = true) -> UInt8? {
            store.withStoredFrame(newerThan: last, presenting: presenting) { view, _ in view.pixels[0] }
        }

        publish(1, flip: false)
        #expect(renderer.uploadIfNeeded(presenting: true))
        publish(2, flip: true)
        publish(3, flip: false)
        publish(4, flip: false)
        #expect(read(1, presenting: false) == 4)
        #expect(read(1) == 2)
        #expect(read(2) == 4)
        publish(5, flip: true)
        publish(6, flip: false)
        publish(7, flip: true)
        #expect(read(4) == 7)
        publish(8, flip: true)
        publish(9, flip: true)
        publish(10, flip: false)
        #expect(read(7) == 9)
        #expect(read(9) == 10)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func rendererCatchesUpAfterFlipExpires() throws {
        let store = FrameStore(flipHold: .zero)
        let renderer = try MetalScreenRenderer(frameStore: store)
        for id in [UInt64(12), 13] {
            [UInt8](repeating: 1, count: 640 * 4).withUnsafeBytes {
                store.publish(width: 640, height: 1, bytesPerRow: 2560, pixels: $0, flip: true, renderID: id)
            }
        }
        #expect(store.withStoredFrame(newerThan: 0, presenting: true) { frame, _ in frame.renderID } == 13)
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.uploadIfNeeded(presenting: true))
        #expect(renderer.statistics.uploads == 1)
    }

    private static func publish(_ store: FrameStore, value: UInt8) {
        let pixels = [UInt8](repeating: value, count: 640 * 400 * 4)
        pixels.withUnsafeBytes { store.publish(width: 640, height: 400, bytesPerRow: 640 * 4, pixels: $0) }
    }

    private func publish565(to store: FrameStore, width: Int, height: Int, pitch: Int, sli: Bool) -> Data {
        var planes = [UInt16](repeating: 0x55aa, count: pitch * height)
        var expected = [UInt32](repeating: 0, count: width * height)
        for y in 0..<height {
            let row = sli ? y / 2 + (y & 1) * ((height + 1) / 2) : y
            for x in 0..<width {
                let v = UInt32(truncatingIfNeeded: y * width + x) & 0xffff
                planes[row * pitch + x] = UInt16(v)
                let r = v >> 11, g = (v >> 5) & 63, b = v & 31
                let red = (r * 8 + r / 4) << 16
                let green = (g * 4 + g / 16) << 8
                expected[y * width + x] = red | green | (b * 8 + b / 4)
            }
        }
        planes.withUnsafeBufferPointer { buffer in
            let first = buffer.baseAddress!
            let other = sli ? first + pitch * ((height + 1) / 2) : nil
            store.publish(width: width, height: height,
                          native: RGB565Planes(primary: first, odd: other, pitch: pitch))
        }
        return expected.withUnsafeBytes { Data($0) }
    }

    @Test func rgb565WithoutMetal() {
        let store = FrameStore()
        for sli in [false, true] {
            let expected = publish565(to: store, width: 512, height: 129, pitch: 576, sli: sli)
            #expect(store.inspectLatestFrame()?.content == .nonBlack)
            #expect(store.packedFrame(newerThan: 0) == nil)
            let sequence = store.withFrame(newerThan: 0) { frame in
                #expect(Data(frame.pixels) == expected)
            }
            #expect(sequence == store.sequence)
        }
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func metalWeavesAndExpandsRGB565() throws {
        let device = try #require(MTLCreateSystemDefaultDevice())
        let store = FrameStore(), reference = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store, device: device)
        let copied = try MetalScreenRenderer(frameStore: reference, device: device, shareFrames: false)
        let alignment = device.minimumLinearTextureAlignment(for: .r16Uint)
        for (width, height, pitch, sli) in [(512, 128, 512, false), (512, 129, 576, true),
                                             (800, 600, 832, false), (1024, 768, 1024, true),
                                             (633, 401, 640, true)] {
            let before = renderer.statistics.rgb565Frames
            let data = publish565(to: store, width: width, height: height, pitch: pitch, sli: sli)
            data.withUnsafeBytes { bytes in
                reference.publish(width: width, height: height, bytesPerRow: width * 4, pixels: bytes)
            }
            #expect(store.inspectLatestFrame() == reference.inspectLatestFrame())
            for filter in ScreenFilter.allCases {
                renderer.filter = filter
                copied.filter = filter
                let size = CGSize(width: width, height: height)
                let actual = try #require(renderer.renderImage(pixelSize: size)?.dataProvider?.data)
                let expected = try #require(copied.renderImage(pixelSize: size)?.dataProvider?.data)
                #expect((actual as Data) == (expected as Data))
            }
            let accelerated = device.hasUnifiedMemory && (width * 2) % alignment == 0
            #expect(renderer.statistics.rgb565Frames - before == (accelerated ? 1 : 0))
            #expect(store.contentHash() == reference.contentHash())
            let saved = try #require(store.makeCGImage()?.dataProvider?.data)
            #expect((saved as Data) == data)
        }
        Self.publish(store, value: 0x91)
        Self.publish(reference, value: 0x91)
        #expect(store.contentHash() == reference.contentHash())
        #expect(renderer.uploadIfNeeded())
    }

    @Test func validatesStorageAndIgnoresPadding() throws {
        let store = FrameStore()
        #expect(store.makeCGImage() == nil)
        #expect(store.contentHash() == 0)
        Self.publish(store, value: 0)
        // No padding is required after the last row.
        let pixels = Array(UInt8(1)...UInt8(28))
        pixels.withUnsafeBytes { source in
            store.publish(width: 3, height: 2, bytesPerRow: 16, pixels: source)
            store.publish(width: Int.max, height: 1, bytesPerRow: 16, pixels: source)
            store.publish(width: 2, height: Int.max, bytesPerRow: Int.max, pixels: source)
            store.publish(width: 3, height: 2, bytesPerRow: 17, pixels: source)
            store.publish(width: 3, height: 2, bytesPerRow: 11, pixels: source)
        }
        let expected = Data(pixels[0..<12] + pixels[16..<28])
        let sequence = store.withFrame(newerThan: 1) { frame in
            #expect(frame.bytesPerRow == 12)
            #expect(Data(frame.pixels) == expected)
        }
        #expect(sequence == 2)
        #expect(store.withFrame(newerThan: 2) { _ in Issue.record("duplicate frame") } == nil)
        let saved = try #require(store.makeCGImage())
        Self.publish(store, value: 1)
        #expect((saved.dataProvider?.data as Data?) == expected)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func sharedAndCopiedImagesAgree() throws {
        let device = try #require(MTLCreateSystemDefaultDevice())
        let store = FrameStore(), reference = FrameStore()
        // The first frame can predate attachment of the Metal view.
        Self.publish(store, value: 0x33)
        let renderer = try MetalScreenRenderer(frameStore: store, device: device)
        let copied = try MetalScreenRenderer(frameStore: reference, device: device, shareFrames: false)
        #expect(renderer.uploadIfNeeded())
        #expect(renderer.statistics.sharedFrames == 0)
        let alignment = device.minimumLinearTextureAlignment(for: .bgra8Unorm)
        for (width, height) in [(640, 400), (633, 401), (640, 480), (320, 200)] {
            let stride = width * 4 + 9
            var pixels = [UInt8](repeating: 0, count: stride * height - 9)
            for i in pixels.indices { pixels[i] = UInt8(truncatingIfNeeded: i &* 173 &+ i / 83) }
            let shared = renderer.statistics.sharedFrames
            pixels.withUnsafeBytes { src in
                for destination in [store, reference] {
                    destination.publish(width: width, height: height, bytesPerRow: stride, pixels: src)
                }
            }
            #expect(store.contentHash() == reference.contentHash())
            let saved = try #require(store.makeCGImage()?.dataProvider?.data)
            #expect((saved as Data) == (reference.makeCGImage()?.dataProvider?.data as Data?))
            for filter in ScreenFilter.allCases {
                renderer.filter = filter
                copied.filter = filter
                let size = CGSize(width: 839, height: 571)
                let a = try #require(renderer.renderImage(pixelSize: size)?.dataProvider?.data)
                let b = try #require(copied.renderImage(pixelSize: size)?.dataProvider?.data)
                #expect((a as Data) == (b as Data))
            }
            let aligned = alignment > 0 && width * 4 % alignment == 0
            #expect(renderer.statistics.sharedFrames - shared == (device.hasUnifiedMemory && aligned ? 1 : 0))
            #expect(copied.statistics.sharedFrames == 0)
        }
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func pinnedFramesAreNeverOverwritten() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        func latest() -> MetalFrame? { store.withStoredFrame(newerThan: 0) { _, shared in shared } ?? nil }
        var pinned: [MetalFrame] = []
        for value in UInt8(1)...5 {
            Self.publish(store, value: value)
            pinned.append(try #require(latest()))
            #expect(renderer.uploadIfNeeded())
        }
        let snapshot = try #require(store.makeCGImage()?.dataProvider?.data)
        // Simulate slow GPU submissions or multiple displays retaining all
        // slots. The next frame must still be published via the copy path.
        for value in UInt8(6)...10 {
            Self.publish(store, value: value)
            #expect(latest() == nil)
            #expect(renderer.uploadIfNeeded())
        }
        #expect(renderer.statistics.sharedFrames == 5)
        #expect(renderer.statistics.uploads == 10)
        for (index, frame) in pinned.enumerated() {
            let data = try #require(frame.pixels)
            #expect(data.allSatisfy { $0 == UInt8(index + 1) })
        }
        let ids = Set(pinned.map(ObjectIdentifier.init))
        pinned.removeAll()
        for value in UInt8(11)...25 {
            Self.publish(store, value: value)
            let frame = try #require(latest())
            #expect(ids.contains(ObjectIdentifier(frame)))
            #expect(renderer.uploadIfNeeded())
        }
        #expect(renderer.statistics.sharedFrames == 20)
        #expect((snapshot as Data).allSatisfy { $0 == 5 })
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func concurrentProducerDoesNotTearFrames() async throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        renderer.filter = .nearest
        let layer = CAMetalLayer()
        let size = CGSize(width: 640, height: 400)
        renderer.configure(layer, drawableSize: size)
        Self.publish(store, value: 0)
        #expect(renderer.uploadIfNeeded())
        let producer = Task.detached {
            let frames = [0x14, 0xfb, 0x86, 0x42].map { [UInt8](repeating: UInt8($0), count: 640 * 400 * 4) }
            for i in 0..<1024 {
                if Task.isCancelled { break }
                frames[i % frames.count].withUnsafeBytes {
                    store.publish(width: 640, height: 400, bytesPerRow: 640 * 4, pixels: $0)
                }
                if i % 4 == 0 { await Task.yield() }
            }
        }
        defer { producer.cancel() }
        for _ in 0..<12 {
            renderer.draw(to: layer)
            let data = try #require(renderer.renderImage(pixelSize: size)?.dataProvider?.data)
            let solid = (data as Data).withUnsafeBytes { bytes in
                let words = bytes.bindMemory(to: UInt32.self)
                guard let first = words.first else { return false }
                return words.allSatisfy { $0 == first }
            }
            #expect(solid)
        }
        await producer.value
        #expect(renderer.uploadIfNeeded())
        renderer.waitForDraws()
        #expect(renderer.statistics.uploads > 1)
    }

    #if os(macOS)
    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func reattachingAViewRedrawsAnUnchangedFrame() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        let size = CGSize(width: 640, height: 400)
        let layer = CAMetalLayer()
        renderer.configure(layer, drawableSize: size)
        Self.publish(store, value: 0x60)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        renderer.draw(to: layer)
        #expect(renderer.statistics.idleTicks == 1)
        #expect(renderer.statistics.firstWindowPresentationTime == nil)

        // Same pixels and drawable dimensions, but the new view still needs
        // its first picture. Nothing in the store forces another upload.
        let view = MTKView(frame: CGRect(origin: .zero, size: size), device: renderer.device)
        view.autoResizeDrawable = false
        view.drawableSize = size
        renderer.configure(view, automaticRefresh: false)
        #expect(view.isPaused && !view.enableSetNeedsDisplay)
        #expect(view.delegate === renderer)
        view.draw()
        renderer.waitForDraws()
        #expect(renderer.statistics.draws == 2)
        #expect(renderer.statistics.uploads == 1)
        #expect(renderer.statistics.ticks == 3)
        view.draw()
        #expect(renderer.statistics.idleTicks == 2)
        renderer.configure(view)
        #expect(!view.isPaused)
        view.isPaused = true
    }
    #endif

    @Test func aLateSkippedPictureIsRetriedEvenAfterTheFirstPresentation() {
        var window = MetalScreenRenderer.WindowPresentation()
        let first = window.submit(retry: false)
        #expect(first.awaitingFirstTime)
        window.presented(first, time: 3.75, at: 10)
        #expect(window.firstTime == 3.75)
        #expect(!window.retryDue(at: 11))

        let last = window.submit(retry: false)
        #expect(!last.awaitingFirstTime)
        window.presented(last, time: 0, at: 20)
        #expect(!window.retryDue(at: 20))
        #expect(window.retryDue(at: 21))
        // Missing drawables consume no retry. A new submission clears it.
        #expect(window.retryDue(at: 26))
        let retry = window.submit(retry: true)
        #expect(!window.retryDue(at: 27))
        window.presented(retry, time: 4, at: 27)
        #expect(window.firstTime == 3.75)
        #expect(!window.retryDue(at: 1_000))
    }

    @Test func skippedStaticPicturesBackOffAndStopUntilSomethingChanges() {
        var window = MetalScreenRenderer.WindowPresentation()
        var draw = window.submit(retry: false)
        var tick = 0
        for delay in [1, 2, 4, 8, 16, 32, 64] {
            window.presented(draw, time: 0, at: tick)
            tick += delay
            #expect(!window.retryDue(at: tick - 1))
            #expect(window.retryDue(at: tick))
            draw = window.submit(retry: true)
        }
        window.presented(draw, time: 0, at: tick)
        #expect(!window.retryDue(at: tick + 1_000))
        #expect(window.firstTime == nil)
        let next = window.submit(retry: false)
        window.presented(next, time: 0, at: tick + 2_000)
        #expect(window.retryDue(at: tick + 2_001))
    }

    @Test func presentationCallbacksCannotRedrawOldPicturesOrReplacementWindows() {
        var window = MetalScreenRenderer.WindowPresentation()
        let first = window.submit(retry: false)
        let older = window.submit(retry: false)
        let current = window.submit(retry: false)
        window.presented(older, time: 0, at: 4)
        #expect(!window.retryDue(at: 6))
        window.presented(current, time: 0, at: 7)
        window.presented(first, time: 2, at: 7)
        #expect(window.firstTime == 2)
        #expect(window.retryDue(at: 8))
        let replacement = window.submit(retry: false)
        #expect(!window.retryDue(at: 9))
        let previous = window.submit(retry: false)
        window.reset()
        window.presented(replacement, time: 3, at: 10)
        window.presented(previous, time: 0, at: 11)
        #expect(window.firstTime == nil)
        #expect(!window.retryDue(at: 12))
        let visible = window.submit(retry: false)
        window.presented(visible, time: 4, at: 13)
        #expect(window.firstTime == 4)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func anUnavailableDrawableDoesNotConsumeTheFrame() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        let layer = CAMetalLayer()
        let size = CGSize(width: 640, height: 400)
        renderer.configure(layer, drawableSize: size)
        Self.publish(store, value: 0x10)
        renderer.draw(to: layer)
        renderer.waitForDraws()

        Self.publish(store, value: 0x20)
        renderer.drawRefresh(drawableSize: size, window: false) { nil }
        #expect(renderer.statistics.droppedNoDrawable == 1)
        #expect(renderer.statistics.uploads == 1)
        #expect(renderer.statistics.draws == 1)

        // The next refresh should use the latest desktop and count the
        // one that never reached a drawable as a skipped frame.
        Self.publish(store, value: 0x30)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.statistics.uploads == 2)
        #expect(renderer.statistics.draws == 2)
        #expect(renderer.statistics.framesNotShown == 1)

        // A static picture has no further publication to trigger a retry.
        Self.publish(store, value: 0x40)
        renderer.drawRefresh(drawableSize: size, window: false) { nil }
        #expect(renderer.statistics.uploads == 2)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.statistics.uploads == 3)
        #expect(renderer.statistics.draws == 3)
        #expect(renderer.statistics.framesNotShown == 1)
        renderer.draw(to: layer)
        #expect(renderer.statistics.idleTicks == 1)
    }

    @Test(.enabled(if: MTLCreateSystemDefaultDevice()?.hasUnifiedMemory == true, "needs shared memory"))
    func aMissedRefreshPreservesTheFirstUnseenFlip() throws {
        let store = FrameStore(flipHold: .seconds(60))
        let renderer = try MetalScreenRenderer(frameStore: store)
        let layer = CAMetalLayer()
        let size = CGSize(width: 640, height: 400)
        renderer.configure(layer, drawableSize: size)
        [UInt8](repeating: 0x20, count: 640 * 400 * 4).withUnsafeBytes {
            store.publish(width: 640, height: 400, bytesPerRow: 640 * 4, pixels: $0, flip: true, renderID: 77)
        }
        renderer.drawRefresh(drawableSize: size, window: false) { nil }
        #expect(renderer.statistics.uploads == 0)

        // Switch to a packed desktop before a drawable becomes available.
        // The first successful draw must still use the original page.
        _ = publish565(to: store, width: 640, height: 320, pitch: 640, sli: false)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.statistics.draws == 1)
        #expect(renderer.statistics.uploads == 1)
        #expect(renderer.viewport(in: size).height == 400)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.statistics.draws == 2)
        #expect(renderer.statistics.uploads == 2)
        #expect(renderer.viewport(in: size).height == 320)
        #expect(renderer.statistics.framesNotShown == 0)
    }

    /// Draws into a CAMetalLayer the way the window's view does: a refresh
    /// uploads a newer frame and draws, and draws nothing otherwise.
    @Test(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
    func presentsEachChangeOnce() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        let layer = CAMetalLayer()
        renderer.configure(layer, drawableSize: CGSize(width: 960, height: 600))

        // The first refresh draws (clears) even without a frame.
        renderer.draw(to: layer)
        #expect(renderer.statistics.draws == 1)
        renderer.draw(to: layer)
        #expect(renderer.statistics.idleTicks == 1)

        Self.publish(store, value: 0x20)
        renderer.draw(to: layer)
        #expect(renderer.statistics.uploads == 1)
        #expect(renderer.statistics.draws == 2)
        renderer.draw(to: layer)
        #expect(renderer.statistics.idleTicks == 2)

        // Two frames between refreshes: the first is never shown. (Wait
        // for the GPU first, so that the in-flight limit does not skip it.)
        renderer.waitForDraws()
        Self.publish(store, value: 0x40)
        Self.publish(store, value: 0x60)
        renderer.draw(to: layer)
        #expect(renderer.statistics.uploads == 2)
        #expect(renderer.statistics.framesNotShown == 1)
        #expect(renderer.statistics.draws == 3)

        // A new drawable size redraws without an upload.
        renderer.waitForDraws()
        layer.drawableSize = CGSize(width: 640, height: 400)
        renderer.draw(to: layer)
        #expect(renderer.statistics.uploads == 2)
        #expect(renderer.statistics.draws == 4)
        #expect(renderer.statistics.ticks == 6)
        #expect(renderer.statistics.droppedPresents == 0)
        renderer.waitForDraws()
    }
}
