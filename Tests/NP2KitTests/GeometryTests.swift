//
// GeometryTests.swift: presentation geometry.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Testing
@testable import NP2Kit

struct GeometryTests {
    @Test func displaySizes() {
        #expect(ScreenGeometry.displaySize(width: 640, height: 400, aspect: .squarePixels) == CGSize(width: 640, height: 400))
        #expect(ScreenGeometry.displaySize(width: 640, height: 400, aspect: .fourByThree) == CGSize(width: 640, height: 480))
        #expect(ScreenGeometry.displaySize(width: 640, height: 480, aspect: .fourByThree) == CGSize(width: 640, height: 480))
        #expect(ScreenGeometry.displaySize(width: 640, height: 480, aspect: .squarePixels) == CGSize(width: 640, height: 480))
        #expect(ScreenGeometry.displaySize(width: 0, height: 400, aspect: .squarePixels) == .zero)
    }

    @Test func fitting() {
        let content = CGSize(width: 640, height: 400)
        // Wider window: pillarbox.
        let r = ScreenGeometry.fit(content, in: CGSize(width: 1600, height: 800))
        #expect(r == CGRect(x: 160, y: 0, width: 1280, height: 800))
        // Taller window: letterbox.
        let t = ScreenGeometry.fit(content, in: CGSize(width: 640, height: 1000))
        #expect(t == CGRect(x: 0, y: 300, width: 640, height: 400))
        // Integer scale.
        let i = ScreenGeometry.fit(content, in: CGSize(width: 1500, height: 1000), integerScale: true)
        #expect(i.size == CGSize(width: 1280, height: 800))
        // Pixel fit rounds.
        let p = ScreenGeometry.pixelFit(CGSize(width: 640, height: 480), in: CGSize(width: 1001, height: 700))
        #expect(p.width == p.width.rounded() && p.minX == p.minX.rounded())
        #expect(abs(p.width / p.height - 4.0 / 3.0) < 0.01)
    }

    @Test func sharpPrescaleAndZoom() {
        #expect(ScreenGeometry.sharpPrescale(source: 640, destination: 1920) == 3)
        #expect(ScreenGeometry.sharpPrescale(source: 640, destination: 1900) == 2)
        #expect(ScreenGeometry.sharpPrescale(source: 640, destination: 500) == 1)
        #expect(ScreenGeometry.zoomedSize(.pc98, aspect: .squarePixels, zoom: 2) == CGSize(width: 1280, height: 800))
        #expect(ScreenGeometry.zoomedSize(.pc98, aspect: .fourByThree, zoom: 1) == CGSize(width: 640, height: 480))
    }
}
