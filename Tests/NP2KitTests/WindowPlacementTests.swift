//
// WindowPlacementTests.swift: windows kept on the screen.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Testing
@testable import NP2Kit

struct WindowPlacementTests {
    /// 1920 x 1080 with the menu bar and a Dock at the bottom: the visible
    /// frame starts 83 pt up and ends below the menu bar.
    private let visible = CGRect(x: 0, y: 83, width: 1920, height: 972)

    /// The Settings window of the GUI pass: opened with its top 271 pt
    /// below the top of the screen, 848 pt tall, its bottom 39 pt below
    /// the screen; it moves up by what it needs plus the margin.
    @Test func movesUpOntoTheScreen() {
        let frame = CGRect(x: 600, y: 1080 - 271 - 848, width: 680, height: 848)
        let placed = WindowPlacement.keepInside(frame, visible: visible, margin: 20)
        #expect(placed.size == frame.size)
        #expect(placed.minY == visible.minY + 20)
        #expect(placed.minX == frame.minX)
        #expect(visible.contains(placed))
    }

    /// The first launch: the main window (Double Size with its bars) in
    /// the middle of the visible area, and one too tall kept on it.
    @Test func centresTheFirstWindow() {
        let frame = CGRect(x: 0, y: 500, width: 1280, height: 892)
        let placed = WindowPlacement.centred(frame, visible: visible)
        #expect(placed.size == frame.size)
        #expect(placed.midX == visible.midX)
        #expect(abs(placed.midY - visible.midY) <= 0.5)
        #expect(visible.contains(placed))
        let tall = CGRect(x: 10, y: 0, width: 800, height: 1200)
        let kept = WindowPlacement.centred(tall, visible: visible)
        #expect(kept.maxY == visible.maxY)
        #expect(kept.midX == visible.midX)
    }

    @Test func leavesAWindowOnTheScreenAlone() {
        let frame = CGRect(x: 0, y: 83, width: 680, height: 972)
        #expect(WindowPlacement.keepInside(frame, visible: visible, margin: 20) == frame)
        let inside = CGRect(x: 100, y: 200, width: 680, height: 500)
        #expect(WindowPlacement.keepInside(inside, visible: visible, margin: 20) == inside)
    }

    @Test func movesDownLeftAndRight() {
        let high = CGRect(x: -50, y: 1000, width: 680, height: 400)
        let placed = WindowPlacement.keepInside(high, visible: visible, margin: 20)
        #expect(placed.maxY == visible.maxY - 20)
        #expect(placed.minX == 20)
        let right = CGRect(x: 1700, y: 300, width: 680, height: 400)
        #expect(WindowPlacement.keepInside(right, visible: visible, margin: 20).maxX == visible.maxX - 20)
    }

    /// Taller than the screen: the title bar stays on it.
    @Test func tooTallKeepsTheTop() {
        let tall = CGRect(x: 100, y: -400, width: 680, height: 1200)
        let placed = WindowPlacement.keepInside(tall, visible: visible, margin: 20)
        #expect(placed.maxY == visible.maxY)
    }

    /// A 13-inch laptop: about 800 pt visible; the Settings panes get what
    /// is left after the margins and the window chrome.
    @Test func maxContentHeight() {
        #expect(WindowPlacement.maxContentHeight(visibleHeight: 800, chrome: 130, margin: 20,
                                                 minimum: 240, maximum: 760) == 630)
        #expect(WindowPlacement.maxContentHeight(visibleHeight: 2000, chrome: 130, margin: 20,
                                                 minimum: 240, maximum: 760) == 760)
        #expect(WindowPlacement.maxContentHeight(visibleHeight: 300, chrome: 130, margin: 20,
                                                 minimum: 240, maximum: 760) == 240)
    }

    /// The main window's first size: 2x where it fits, else 1x.
    @Test func largestFactor() {
        let picture = CGSize(width: 640, height: 400)
        let chrome = CGSize(width: 0, height: 52 + 24 + 28)
        #expect(WindowPlacement.largestFactor([1, 2], content: picture, chrome: chrome,
                                              fitting: visible.size) == 2)
        #expect(WindowPlacement.largestFactor([1, 2], content: picture, chrome: chrome,
                                              fitting: CGSize(width: 1440, height: 800)) == 1)
        #expect(WindowPlacement.largestFactor([1, 2], content: picture, chrome: chrome,
                                              fitting: CGSize(width: 600, height: 300)) == 1)
    }
}
