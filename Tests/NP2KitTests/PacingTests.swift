//
// PacingTests.swift: frame pacing arithmetic.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Testing
@testable import NP2Kit

struct PacingTests {
    @Test func latencyTrimsRecordEarlierRenderStall() throws {
        var trace = AudioDropTrace()
        for i: UInt64 in 0...6 {
            trace.record(frame: 100+i, end: 1_000+i*20, rendered: i < 2 ? 10 : (i < 6 ? 50 : 90),
                         dropped: i < 6 ? 7 : 82, queued: i < 6 ? Int(20*i) : 25, target: 30)
        }
        let event = try #require(trace.events.first)
        #expect(trace.events.count == 1)
        #expect(event.frame == 106)
        #expect(event.end == 1_120)
        #expect(event.interval == 20)
        #expect(event.unchanged == 60)
        #expect(event.dropped == 75)
        #expect(event.previousQueued == 100)
        #expect(event.queued == 25)
        #expect(event.target == 30)
    }

    @Test func latencyTrimsRequireConsecutiveSamples() throws {
        var trace = AudioDropTrace()
        func point(_ frame: UInt64, _ end: UInt64, _ rendered: UInt64, _ dropped: UInt64, _ target: Int = 10) {
            trace.record(frame: frame, end: end, rendered: rendered, dropped: dropped,
                         queued: 10, target: target)
        }
        point(4, 100, 10, 1)
        trace.invalidate()
        point(5, 150, 10, 2)
        point(8, 180, 20, 3)
        point(9, 190, 30, 4, 0)
        point(10, 200, 40, 5)
        point(11, 180, 40, 6)
        point(12, 200, 0, 7)
        point(13, 220, 0, 1)
        #expect(trace.events.isEmpty)
        point(14, 240, 40, 2)
        let event = try #require(trace.events.first)
        #expect(event.unchanged == 0)
        #expect(event.dropped == 1)
    }

    @Test func latencyTrimsBoundOutput() throws {
        var trace = AudioDropTrace()
        for i: UInt64 in 0...1000 {
            trace.record(frame: i, end: i*10, rendered: i, dropped: i+(i >= 750 ? 1_000 : 0),
                         queued: 10, target: 10)
        }
        #expect(trace.events.count == 13)
        #expect(trace.events.prefix(12).map(\.frame) == Array(UInt64(1)...12))
        let event = try #require(trace.events.last)
        #expect(event.frame == 750)
        #expect(event.dropped == 1_001)
    }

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
