//
// RendererBenchmarks.swift: optional Metal handoff and drawing benchmarks.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Darwin
import Foundation
import Metal
import QuartzCore
import Testing
@testable import NP2Kit

@MainActor
struct RendererBenchmarks {
    // NP2A_BENCH_RENDERER=1 swift test -c release --filter RendererBenchmarks
    // Run both paths in the same build. Time the CPU handoff separately
    // so that GPU scheduling and drawable availability cannot affect it.
    @Test(.enabled(if: ProcessInfo.processInfo.environment["NP2A_BENCH_RENDERER"] == "1"))
    func handoff() throws {
        let device = try #require(MTLCreateSystemDefaultDevice())
        let copy = try MetalScreenRenderer(frameStore: FrameStore(), device: device, shareFrames: false)
        let normal = try MetalScreenRenderer(frameStore: FrameStore(), device: device)
        let warm = 100, samples = 1000
        print("Metal \(device.name), alignment \(device.minimumLinearTextureAlignment(for: .bgra8Unorm))")
        print("size trial path publish_us acquire_us total_us shared")
        for (width, height) in [(640, 400), (640, 480), (800, 600), (1024, 768), (633, 401)] {
            var pixels = [UInt8](repeating: 0, count: width * height * 4)
            for i in pixels.indices { pixels[i] = UInt8(truncatingIfNeeded: i &* 137 &+ i / 613) }
            for trial in 1...7 {
                for renderer in trial.isMultiple(of: 2) ? [normal, copy] : [copy, normal] {
                    let store = renderer.frameStore
                    var publish: UInt64 = 0, acquire: UInt64 = 0
                    let start = renderer.statistics
                    for i in 0..<(warm + samples) {
                        autoreleasepool {
                            pixels[i] = UInt8(truncatingIfNeeded: i &+ trial)
                            let a = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW)
                            pixels.withUnsafeBytes {
                                store.publish(width: width, height: height, bytesPerRow: width * 4, pixels: $0)
                            }
                            let b = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW)
                            renderer.uploadIfNeeded()
                            let c = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW)
                            if i >= warm { publish += b - a; acquire += c - b }
                        }
                    }
                    #expect(renderer.statistics.uploads - start.uploads == warm + samples)
                    let shared = renderer.statistics.sharedFrames - start.sharedFrames
                    let path = renderer === copy ? "copy" : "default"
                    let times = [publish, acquire, publish + acquire].map {
                        String(format: "%.4f", Double($0) / Double(1000 * samples))
                    }
                    print("\(width)x\(height) \(trial) \(path) \(times.joined(separator: " ")) \(shared)")
                }
                #expect(normal.frameStore.contentHash() == copy.frameStore.contentHash())
            }
        }
        #if os(macOS)
        try presentation(copy: copy, normal: normal, layer: nil)
        // nextDrawable can be paced by the compositor even with sync off.
        // Opt into this longer presentation test independently.
        if ProcessInfo.processInfo.environment["NP2A_BENCH_LAYER"] == "1" {
            let layer = CAMetalLayer()
            layer.displaySyncEnabled = false
            try presentation(copy: copy, normal: normal, layer: layer)
        }
        #endif
    }

    #if os(macOS)
    // A preallocated render target isolates GPU work and the time from
    // publication to completion. The optional layer path batches three
    // submits to exercise the in-flight pool, including drawable waits.
    private func presentation(copy: MetalScreenRenderer, normal: MetalScreenRenderer, layer: CAMetalLayer?) throws {
        let warm = 60, samples = 300, batch = 3
        let mode = layer == nil ? "offscreen" : "layer"
        print("mode source target filter trial path frames wall_us shared drawn dropped gpu_us")
        for (width, height) in [(640, 400), (1024, 768), (633, 401)] {
            let target = CGSize(width: width * 2, height: height * 2)
            if let layer { normal.configure(layer, drawableSize: target) }
            let desc = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: MetalScreenRenderer.pixelFormat, width: width * 2, height: height * 2, mipmapped: false)
            desc.storageMode = .private
            desc.usage = .renderTarget
            let texture = try #require(normal.device.makeTexture(descriptor: desc))
            var pixels = [UInt8](repeating: 0, count: width * height * 4)
            for i in pixels.indices { pixels[i] = UInt8(truncatingIfNeeded: i &* 137 &+ i / 613) }
            let filters: [ScreenFilter] = width == 640 ? ScreenFilter.allCases : [.sharpBilinear]
            for filter in filters {
                for trial in 1...7 {
                    for renderer in trial.isMultiple(of: 2) ? [normal, copy] : [copy, normal] {
                        renderer.filter = filter
                        // Both paths must see the same sequence of changes.
                        for i in 0..<(warm + samples) { pixels[i] = 0 }
                        let start = renderer.statistics
                        var elapsed: UInt64 = 0
                        var completed = 0
                        var gpu: Double = 0
                        for base in stride(from: 0, to: warm + samples, by: batch) {
                            let a = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW)
                            for i in base..<(base + batch) {
                                autoreleasepool {
                                    pixels[i] = UInt8(truncatingIfNeeded: i &+ trial)
                                    pixels.withUnsafeBytes {
                                        renderer.frameStore.publish(width: width, height: height,
                                                                    bytesPerRow: width * 4, pixels: $0)
                                    }
                                    if let layer {
                                        renderer.draw(to: layer)
                                    } else if renderer.uploadIfNeeded(), let command = renderer.renderOffscreen(into: texture) {
                                        completed += 1
                                        if i >= warm { gpu += command.gpuEndTime - command.gpuStartTime }
                                    }
                                }
                            }
                            if layer != nil { renderer.waitForDraws() }
                            if base >= warm { elapsed += clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - a }
                            try #require(renderer.statistics.droppedPresents == start.droppedPresents)
                        }
                        let end = renderer.statistics
                        let shared = end.sharedFrames - start.sharedFrames
                        let drawn = layer == nil ? completed : end.draws - start.draws
                        #expect(drawn == warm + samples)
                        #expect(end.uploads - start.uploads == drawn)
                        #expect(end.framesNotShown == start.framesNotShown)
                        let path = renderer === copy ? "copy" : "default"
                        let us = String(format: "%.4f", Double(elapsed) / Double(1000 * samples))
                        let gpuUS = layer == nil ? String(format: "%.4f", gpu * 1e6 / Double(samples)) : "-"
                        print("\(mode) \(width)x\(height) \(width * 2)x\(height * 2) \(filter.rawValue) \(trial) \(path)"
                              + " \(samples) \(us) \(shared) \(drawn) \(end.droppedPresents - start.droppedPresents) \(gpuUS)")
                    }
                    #expect(normal.frameStore.contentHash() == copy.frameStore.contentHash())
                }
            }
        }
    }
    #endif
}
