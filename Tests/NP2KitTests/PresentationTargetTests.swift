// Copyright (c) 2027 shunnag. MIT licence (see LICENSE).

import Foundation
import Metal
import QuartzCore
import Testing
@testable import NP2Kit

@MainActor
@Suite(.enabled(if: MTLCreateSystemDefaultDevice() != nil, "needs a Metal device"))
struct PresentationTargetTests {
    private func publish(_ store: FrameStore, value: UInt8) {
        [UInt8](repeating: value, count: 256 * 32 * 4).withUnsafeBytes {
            store.publish(width: 256, height: 32, bytesPerRow: 256 * 4, pixels: $0)
        }
    }

    @Test func aClearIsNotAScreenshot() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        let size = CGSize(width: 256, height: 32)
        #expect(renderer.renderImage(pixelSize: size) == nil)
        publish(store, value: 0)
        for bad in [CGFloat.nan, .infinity, -.infinity, .greatestFiniteMagnitude, -1, 0.49, 32_769] {
            #expect(renderer.renderImage(pixelSize: CGSize(width: bad, height: 32)) == nil)
            #expect(renderer.renderImage(pixelSize: CGSize(width: 256, height: bad)) == nil)
        }
        #expect(renderer.uploadCount == 0)
        // The 8:1 viewport rounds to zero rows at this size.
        #expect(renderer.renderImage(pixelSize: CGSize(width: 1, height: 1)) == nil)
        // A genuinely black source is still a valid picture.
        let image = try #require(renderer.renderImage(pixelSize: size))
        #expect(image.width == 256 && image.height == 32)
        #expect(renderer.uploadCount == 1)
    }

    @Test func failedUploadDoesNotReturnAPreviousPicture() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        publish(store, value: 10)
        #expect(renderer.screenshot()?.width == 256)
        // Valid CPU pixels, wider than any supported 2D texture.
        let width = 32_769
        [UInt8](repeating: 70, count: width * 4).withUnsafeBytes {
            store.publish(width: width, height: 1, bytesPerRow: width * 4, pixels: $0)
        }
        #expect(store.size.width == width)
        #expect(renderer.screenshot() == nil)
        #expect(renderer.renderImage(pixelSize: CGSize(width: 256, height: 32)) == nil)
        #expect(renderer.uploadCount == 1)
        publish(store, value: 100)
        let fresh = try #require(renderer.screenshot())
        #expect(fresh.width == 256 && fresh.height == 32)
        #expect(renderer.uploadCount == 2)
    }

    @Test func failedPassPreservesAStaticPicture() throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        let size = CGSize(width: 256, height: 32)
        let layer = CAMetalLayer()
        renderer.configure(layer, drawableSize: size)
        publish(store, value: 42)
        var acquisitions = 0
        renderer.drawRefresh(drawableSize: .zero, window: true) {
            acquisitions += 1
            return nil
        }
        #expect(acquisitions == 0)
        // More attempts than the number of in-flight command buffers.
        let drawable = try #require(layer.nextDrawable())
        for _ in 0..<5 {
            renderer.drawRefresh(drawableSize: size, window: true) {
                (MTLRenderPassDescriptor(), drawable)
            }
        }
        #expect(renderer.statistics.droppedNoDrawable == 6)
        #expect(renderer.statistics.droppedBusy == 0)
        #expect(renderer.uploadCount == 0 && renderer.drawCount == 0)
        renderer.draw(to: layer)
        renderer.waitForDraws()
        #expect(renderer.uploadCount == 1 && renderer.drawCount == 1)
        #expect(renderer.statistics.windowRetries == 0)
    }

    @Test func screenshotUsesOnePublicationAcrossModeChanges() async throws {
        let store = FrameStore()
        let renderer = try MetalScreenRenderer(frameStore: store)
        renderer.filter = .nearest
        renderer.aspect = .squarePixels
        let wide = [UInt8](repeating: 55, count: 128 * 32 * 4)
        let tall = [UInt8](repeating: 167, count: 32 * 128 * 4)
        wide.withUnsafeBytes { store.publish(width: 128, height: 32, bytesPerRow: 512, pixels: $0) }
        let producer = Task.detached {
            for _ in 0..<4096 {
                if Task.isCancelled { break }
                tall.withUnsafeBytes { store.publish(width: 32, height: 128, bytesPerRow: 128, pixels: $0) }
                wide.withUnsafeBytes { store.publish(width: 128, height: 32, bytesPerRow: 512, pixels: $0) }
            }
        }
        defer { producer.cancel() }
        for _ in 0..<64 {
            let image = try #require(renderer.screenshot())
            let data = try #require(image.dataProvider?.data) as Data
            let landscape = image.width == 128 && image.height == 32
            #expect(landscape || (image.width == 32 && image.height == 128))
            // Mixing size and pixels from successive frames adds black bars.
            let value: UInt8 = landscape ? 55 : 167
            for y in [0, image.height - 1] {
                for x in [0, image.width - 1] {
                    #expect(data[image.bytesPerRow * y + 4 * x] == value)
                }
            }
            #expect(data[image.bytesPerRow * (image.height / 2) + 4 * (image.width / 2)] == value)
            await Task.yield()
        }
        producer.cancel()
        await producer.value
    }
}
