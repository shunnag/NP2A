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
    private static func publish(_ store: FrameStore, value: UInt8) {
        let pixels = [UInt8](repeating: value, count: 640 * 400 * 4)
        pixels.withUnsafeBytes { store.publish(width: 640, height: 400, bytesPerRow: 640 * 4, pixels: $0) }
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
        renderer.drawRefresh(drawableSize: size) { nil }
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
        renderer.drawRefresh(drawableSize: size) { nil }
        #expect(renderer.statistics.uploads == 2)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.statistics.uploads == 3)
        #expect(renderer.statistics.draws == 3)
        #expect(renderer.statistics.framesNotShown == 1)
        renderer.draw(to: layer)
        #expect(renderer.statistics.idleTicks == 1)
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
