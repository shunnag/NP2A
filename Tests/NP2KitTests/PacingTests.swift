//
// PacingTests.swift: frame pacing arithmetic.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Testing
@testable import NP2Kit

struct PacingTests {
    static let frame: UInt64 = 17_724_000 // 56.42 Hz

    @Test func clockOnlyPacingAdvancesByTheFramePeriod() {
        var pacer = FramePacer()
        #expect(pacer.delay(now: 1000) == 0, "the first frame runs at once")
        pacer.frameCompleted(frameStart: 1000, now: 3_000_000, frameDuration: Self.frame, audioFill: nil, audioTarget: 0)
        #expect(pacer.deadline == 1000 + Self.frame)
        #expect(pacer.delay(now: 3_000_000) == 1000 + Self.frame - 3_000_000)
        // The schedule does not drift with late wake-ups.
        pacer.frameCompleted(frameStart: 1000 + Self.frame + 500_000, now: 1000 + Self.frame + 4_000_000,
                             frameDuration: Self.frame, audioFill: nil, audioTarget: 0)
        #expect(pacer.deadline == 1000 + 2 * Self.frame)
    }

    @Test func audioLevelCorrectsThePeriodWithinBounds() {
        #expect(FramePacer.correction(fill: 2205, target: 2205, gain: 0.05, maxCorrection: 0.05) == 1)
        let full = FramePacer.correction(fill: 4410, target: 2205, gain: 0.05, maxCorrection: 0.05)
        #expect(full > 1 && full <= 1.05)
        let empty = FramePacer.correction(fill: 0, target: 2205, gain: 0.05, maxCorrection: 0.05)
        #expect(empty < 1 && empty >= 0.95)
        #expect(FramePacer.correction(fill: 100_000, target: 2205, gain: 0.05, maxCorrection: 0.05) == 1.05)

        var pacer = FramePacer()
        pacer.frameCompleted(frameStart: 0, now: 1_000_000, frameDuration: Self.frame, audioFill: 6000, audioTarget: 2205)
        let stretched = pacer.deadline!
        #expect(stretched > Self.frame && stretched <= UInt64(Double(Self.frame) * 1.05) + 1)
    }

    @Test func shortPausesKeepTheRemainingFrameDelay() {
        var pacer = FramePacer()
        for n: UInt64 in 0..<48 {
            let start = n * Self.frame
            pacer.frameCompleted(frameStart: start, now: start + 100_000, frameDuration: Self.frame,
                                 audioFill: 2205, audioTarget: 2205)
            let resumed = start + 200_000
            pacer.resume(now: resumed)
            #expect(pacer.delay(now: resumed) == Self.frame - 200_000)
            #expect(pacer.smoothedFill == 2205)
        }
        #expect(pacer.deadline == 48 * Self.frame)
        pacer.resume(now: 100 * Self.frame)
        #expect(pacer.deadline == nil)
        #expect(pacer.smoothedFill == nil)
    }

    @Test func fallingFarBehindResetsTheSchedule() {
        var pacer = FramePacer()
        pacer.frameCompleted(frameStart: 0, now: 1_000_000, frameDuration: Self.frame, audioFill: nil, audioTarget: 0)
        // A 500 ms stall.
        let late: UInt64 = 500_000_000
        pacer.frameCompleted(frameStart: late, now: late + 1_000_000, frameDuration: Self.frame, audioFill: nil, audioTarget: 0)
        #expect(pacer.resyncCount == 1)
        #expect(pacer.deadline == late + 1_000_000)
        #expect(pacer.delay(now: late + 1_000_000) == 0)
        pacer.invalidate()
        #expect(pacer.deadline == nil)
    }

    @Test func speedMeterMeasuresEmulatedOverHostTime() {
        var meter = SpeedMeter()
        meter.windowNanoseconds = 100_000_000
        #expect(meter.record(frameDuration: Self.frame, now: 0) == false)
        var now: UInt64 = 0
        var measured = false
        // Frames twice as fast as real time.
        for _ in 0..<20 {
            now += Self.frame / 2
            measured = meter.record(frameDuration: Self.frame, now: now) || measured
        }
        #expect(measured)
        #expect(abs(meter.speed - 2) < 0.01)
        #expect(abs(meter.framesPerSecond - 2e9 / Double(Self.frame)) < 1)
    }
}
