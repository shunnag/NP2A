//
// FramePacer.swift: real-time pacing arithmetic of the emulation thread.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// Decides when the next emulated frame should start.
///
/// The primary clock is the host's monotonic clock: each frame is scheduled
/// one emulated frame period after the previous one. The period comes from
/// the core (np2a_emulated_time_ns), so it follows the guest's video mode
/// (about 56.4 Hz at 24.8 kHz, 61.5 Hz at 31.5 kHz) instead of assuming
/// 60 Hz. While audio plays, the level of the audio queue adds a small
/// correction (at most +-`maxCorrection`): a fuller queue than the target
/// stretches the period, an emptier one shortens it, so the emulator follows
/// the audio device's clock without drift and the latency stays near the
/// target. When the host falls more than `maxLag` behind (a stall, a busy
/// machine), the backlog is dropped instead of being run at full speed.
public struct FramePacer: Sendable {
    /// Largest relative change of the frame period from the audio correction.
    public var maxCorrection = 0.05
    /// Relative period change per relative queue-level error.
    public var gain = 0.05
    /// How far behind schedule the host may fall before the schedule is reset.
    public var maxLagNanoseconds: UInt64 = 100_000_000
    /// Weight of a new audio-level sample in the smoothed level.
    public var smoothing = 0.1

    /// Host time (ns) at which the next frame should start; nil until the
    /// first frame after a reset of the schedule.
    public private(set) var deadline: UInt64?
    /// Smoothed audio queue level in frames.
    public private(set) var smoothedFill: Double?
    /// Number of times the schedule was reset because the host fell behind.
    public private(set) var resyncCount = 0

    public init() {}

    /// Forgets the schedule (after a pause, a mode change or a reset).
    public mutating func invalidate() {
        deadline = nil
        smoothedFill = nil
    }

    /// A brief pause for a key event or a screenshot can fit entirely in the
    /// wait before the next frame. Discarding that wait on every key-down
    /// and key-up would accelerate the guest and overfill the audio queue.
    /// After a longer pause start afresh, with no backlog to catch up on.
    mutating func resume(now: UInt64) {
        if delay(now: now) == 0 { invalidate() }
    }

    /// Nanoseconds to wait before the next frame; 0 means "run it now".
    public func delay(now: UInt64) -> UInt64 {
        guard let deadline, deadline > now else { return 0 }
        return deadline - now
    }

    /// Factor applied to the frame period for a queue level.
    public static func correction(fill: Double, target: Double, gain: Double, maxCorrection: Double) -> Double {
        guard target > 0 else { return 1 }
        let error = (fill - target) / target
        return 1 + min(max(error * gain, -maxCorrection), maxCorrection)
    }

    /// Records a frame that started at `frameStart` (host ns), lasted
    /// `frameDuration` ns of emulated time and finished at `now`.
    /// audioFill is the audio queue level after the frame (nil: no audio
    /// output, pace by the clock alone); audioTarget the desired level.
    public mutating func frameCompleted(frameStart: UInt64, now: UInt64, frameDuration: UInt64,
                                        audioFill: Int?, audioTarget: Int) {
        let base = deadline ?? frameStart
        var period = Double(frameDuration)
        if let audioFill, audioTarget > 0 {
            let sample = Double(audioFill)
            let smoothed = smoothedFill.map { $0 + (sample - $0) * smoothing } ?? sample
            smoothedFill = smoothed
            period *= Self.correction(fill: smoothed, target: Double(audioTarget),
                                      gain: gain, maxCorrection: maxCorrection)
        } else {
            smoothedFill = nil
        }
        var next = base &+ UInt64(max(period, 0))
        if now > next, now - next > maxLagNanoseconds {
            next = now
            resyncCount += 1
        }
        deadline = next
    }
}

/// Measures the effective speed (emulated time per host time) and the frame
/// rate over windows of about half a second.
public struct SpeedMeter: Sendable {
    public var windowNanoseconds: UInt64 = 500_000_000
    public private(set) var speed: Double = 0
    public private(set) var framesPerSecond: Double = 0
    private var windowStart: UInt64?
    private var emulated: UInt64 = 0
    private var frames = 0

    public init() {}

    public mutating func reset() {
        windowStart = nil
        emulated = 0
        frames = 0
        speed = 0
        framesPerSecond = 0
    }

    /// Restarts the window without clearing the last result (after a pause).
    public mutating func restartWindow() {
        windowStart = nil
        emulated = 0
        frames = 0
    }

    /// Records a frame of `frameDuration` emulated ns finished at host time
    /// `now`. Returns true when a new measurement is available.
    @discardableResult
    public mutating func record(frameDuration: UInt64, now: UInt64) -> Bool {
        guard let start = windowStart else {
            windowStart = now
            emulated = 0
            frames = 0
            return false
        }
        emulated &+= frameDuration
        frames += 1
        let elapsed = now &- start
        guard elapsed >= windowNanoseconds, elapsed > 0 else { return false }
        speed = Double(emulated) / Double(elapsed)
        framesPerSecond = Double(frames) * 1e9 / Double(elapsed)
        windowStart = now
        emulated = 0
        frames = 0
        return true
    }
}
