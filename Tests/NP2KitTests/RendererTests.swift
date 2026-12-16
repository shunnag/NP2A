//
// RendererTests.swift: the renderer's per-refresh presentation path.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Metal
import QuartzCore
import Testing
@testable import NP2Kit

@MainActor
struct RendererTests {
    private static func publish(_ store: FrameStore, value: UInt8) {
        let pixels = [UInt8](repeating: value, count: 640 * 400 * 4)
        pixels.withUnsafeBytes { store.publish(width: 640, height: 400, bytesPerRow: 640 * 4, pixels: $0) }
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
