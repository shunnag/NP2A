// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import Testing
@testable import NP2Kit

struct FramePublisherTests {
    private static func offer(_ value: UInt8, to publisher: inout FramePublisher, at now: UInt64,
                              mode: SpeedMode, dirty: Bool, resized: Bool = false, force: Bool = false,
                              trace: FrameWriteTrace? = nil) {
        let width = resized ? 2 : 1
        let bytes = [UInt8](repeating: value, count: 4 * width)
        bytes.withUnsafeBytes {
            let frame = EmulatorCore.Framebuffer(width: width, height: 1, bytesPerRow: 4 * width,
                                                 pixels: $0, isDirty: dirty, sizeChanged: resized)
            if force {
                publisher.publish(frame, at: now, trace: trace)
            } else {
                publisher.offer(frame, mode: mode, at: now, sizeChanged: resized, trace: trace)
            }
        }
    }

    @Test func timingIsRecordedOnlyWhenAFrameIsCopied() throws {
        let store = FrameStore()
        var publisher = FramePublisher(store)
        let trace = FrameWriteTrace()
        Self.offer(7, to: &publisher, at: 0, mode: .normal, dirty: true, trace: trace)
        let start = try #require(trace.times.start)
        let acquired = try #require(trace.times.acquired)
        let released = try #require(trace.times.released)
        #expect(start <= acquired && acquired <= released)
        #expect(Self.pixel(store) == 7)

        trace.times = .init()
        Self.offer(8, to: &publisher, at: 1, mode: .normal, dirty: false, trace: trace)
        Self.offer(9, to: &publisher, at: 2, mode: .noWait, dirty: true, trace: trace)
        #expect(trace.times.start == nil && trace.times.acquired == nil && trace.times.released == nil)
        #expect(store.sequence == 1)
        Self.offer(10, to: &publisher, at: 9_000_000, mode: .noWait, dirty: false, trace: trace)
        let nextStart = try #require(trace.times.start)
        let nextEnd = try #require(trace.times.released)
        #expect(nextStart >= released && nextEnd >= nextStart)
        #expect(Self.pixel(store) == 10)
    }

    private static func pixel(_ store: FrameStore) -> UInt8? {
        var value: UInt8?
        store.withFrame(newerThan: 0) { value = $0.pixels.first }
        return value
    }

    @Test(arguments: [SpeedMode.noWait, .untilInput])
    func finalPictureSurvivesACleanRefresh(_ mode: SpeedMode) {
        let store = FrameStore()
        var publisher = FramePublisher(store)
        Self.offer(10, to: &publisher, at: 0, mode: mode, dirty: false)
        Self.offer(11, to: &publisher, at: 1, mode: mode, dirty: true)
        Self.offer(12, to: &publisher, at: 2, mode: mode, dirty: true)
        Self.offer(12, to: &publisher, at: 7_999_999, mode: mode, dirty: false)
        #expect(Self.pixel(store) == 10)
        #expect(store.sequence == 1)
        #expect(publisher.pending)
        Self.offer(12, to: &publisher, at: 8_000_000, mode: mode, dirty: false)
        #expect(Self.pixel(store) == 12)
        #expect(!publisher.pending)
        Self.offer(12, to: &publisher, at: 16_000_000, mode: mode, dirty: false)
        #expect(store.sequence == 2)
    }

    @Test(arguments: [SpeedMode.noWait, .untilInput])
    func returningToNormalOrPausingFlushesImmediately(_ mode: SpeedMode) {
        for paused in [true, false] {
            let store = FrameStore()
            var publisher = FramePublisher(store)
            Self.offer(1, to: &publisher, at: 10, mode: mode, dirty: true)
            Self.offer(2, to: &publisher, at: 11, mode: mode, dirty: true)
            #expect(publisher.pending)
            Self.offer(2, to: &publisher, at: 12, mode: paused ? mode : .normal,
                       dirty: false, force: paused)
            #expect(Self.pixel(store) == 2)
            #expect(!publisher.pending)
            Self.offer(2, to: &publisher, at: 8_000_012, mode: .normal, dirty: false)
            #expect(store.sequence == 2)
        }
    }

    @Test func resizeSupersedesPendingAndNormalModeNeverThrottles() {
        let store = FrameStore()
        var publisher = FramePublisher(store)
        Self.offer(1, to: &publisher, at: 1, mode: .normal, dirty: true)
        Self.offer(2, to: &publisher, at: 2, mode: .normal, dirty: true)
        #expect(Self.pixel(store) == 2)
        Self.offer(3, to: &publisher, at: 3, mode: .noWait, dirty: true)
        Self.offer(4, to: &publisher, at: 4, mode: .noWait, dirty: false, resized: true)
        #expect(!publisher.pending)
        #expect(Self.pixel(store) == 4)
        #expect(store.sequence == 3)
        #expect(store.size.width == 2)
    }
}
