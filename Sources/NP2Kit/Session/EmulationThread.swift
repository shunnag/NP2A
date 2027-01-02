//
// EmulationThread.swift: the dedicated thread that owns the emulator core.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Dispatch
import Foundation
import NP2AudioRender
import Synchronization

/// Speed modes of the emulation loop.
public enum SpeedMode: String, CaseIterable, Sendable, Codable {
    /// Real time, paced by the host clock and the audio queue.
    case normal
    /// As fast as the host allows ("no wait").
    case noWait
    /// Unpaced and silent. The host calls resumeOnInput before sending
    /// the first keystroke or click. The guest clock does not change.
    case untilInput
}

/// Snapshot of the core's state sent from the emulation thread to the
/// session.
struct EmulationStatus: Sendable, Equatable {
    var frameCount: UInt64 = 0
    var emulatedNanoseconds: UInt64 = 0
    var driveStatus = DriveStatus(rawValue: 0)
    var floppies: [FloppyDriveState] = Array(repeating: FloppyDriveState(), count: 4)
    var cdDrive: Int?
    var romLoadStatus: ROMLoadStatus?
    var cdPath: String?
    var screenWidth = 0
    var screenHeight = 0
    var speed: Double = 0
    var framesPerSecond: Double = 0
    var resyncCount = 0
    var rsStatus: RSStatus?
    var midi = MIDISummary()
    var midiBytes: UInt64 = 0
}

enum EmulationEvent: Sendable {
    case status(EmulationStatus)
    case message(EmulatorMessage)
    case stopped
}

/// Work queued for the emulation thread. Runs with the core; `cancel` runs
/// instead when the thread stops before the command was taken.
struct EmulationCommand: Sendable {
    let run: @Sendable (EmulationContext) -> Void
    let cancel: @Sendable () -> Void
}

/// What a command sees on the emulation thread. Not Sendable: it never
/// leaves the thread.
final class EmulationContext {
    let core: EmulatorCore
    var publisher: FramePublisher
    var frameStore: FrameStore { publisher.store }
    /// Set by commands that change what the session shows (drives, screen).
    var statusDirty = true
    /// Set by commands that make the pacing schedule meaningless (reset,
    /// state load).
    var scheduleInvalid = false

    init(core: EmulatorCore, frameStore: FrameStore) {
        self.core = core
        publisher = FramePublisher(frameStore)
    }

    /// Copies the current frame into the frame store.
    func publishFrame() {
        try? core.withPresentationFramebuffer { fb in
            publisher.publish(fb, at: DispatchTime.now().uptimeNanoseconds)
        }
    }

    /// Runs frames back to back (no pacing) and publishes the last one.
    func runFrames(_ count: Int) {
        guard count > 0 else { return }
        core.run(frames: count)
        publishFrame()
        statusDirty = true
        scheduleInvalid = true
    }
}

/// The emulation thread. Every call into the core that the facade reserves
/// for the emulation thread happens here: the core is created, run and
/// released on this thread only. Other threads talk to it through a
/// mutex-protected mailbox and a semaphore that wakes it up.
final class EmulationThread: Sendable {
    private struct Mailbox {
        var commands: [EmulationCommand] = []
        var paused = false
        var stopRequested = false
        var speedMode: SpeedMode = .normal
        /// Audio queue level the pacer aims for, in frames (0: no audio).
        var audioTarget = 0
        var finished = false
        var finishWaiters: [CheckedContinuation<Void, Never>] = []
        /// Pause once the core has run this many frames, then resume the
        /// waiter with true (false when the thread stops first).
        var breakpoint: (frame: UInt64, waiter: CheckedContinuation<Bool, Never>)?
    }

    private let mailbox = Mutex(Mailbox())
    private let wakeup = DispatchSemaphore(value: 0)
    let frameStore: FrameStore
    private let onEvent: @Sendable (EmulationThread, EmulationEvent) -> Void

    /// Longest single sleep, so that mode changes are seen promptly.
    private static let maxSleep: UInt64 = 50_000_000

    init(frameStore: FrameStore, paused: Bool, speedMode: SpeedMode,
         onEvent: @escaping @Sendable (EmulationThread, EmulationEvent) -> Void) {
        self.frameStore = frameStore
        self.onEvent = onEvent
        mailbox.withLock {
            $0.paused = paused
            $0.speedMode = speedMode
        }
    }

    /// Starts the thread and returns once the core is up (or throws the
    /// core's initialisation error; the thread has ended then).
    func start(configuration: EmulatorConfiguration, kind: CoreKind) async throws {
        try await withCheckedThrowingContinuation { (started: CheckedContinuation<Void, any Error>) in
            let thread = Thread { [self] in
                self.main(configuration: configuration, kind: kind, started: started)
            }
            thread.name = "NP2A emulation"
            thread.qualityOfService = .userInteractive
            thread.stackSize = 16 << 20
            thread.start()
        }
    }

    // MARK: Control (any thread)

    func enqueue(_ command: EmulationCommand) {
        let accepted = mailbox.withLock { m -> Bool in
            guard !m.finished, !m.stopRequested else { return false }
            m.commands.append(command)
            return true
        }
        if accepted {
            wakeup.signal()
        } else {
            command.cancel()
        }
    }

    func setPaused(_ paused: Bool) {
        mailbox.withLock { $0.paused = paused }
        wakeup.signal()
    }

    func setSpeedMode(_ mode: SpeedMode) {
        mailbox.withLock { $0.speedMode = mode }
        wakeup.signal()
    }

    func setAudioTarget(_ frames: Int) {
        mailbox.withLock { $0.audioTarget = max(frames, 0) }
    }

    /// The audio queue level the pacer aims for, in frames (0: no audio).
    var audioTarget: Int {
        mailbox.withLock { $0.audioTarget }
    }

    /// Runs (if not paused) until the core has run frame frames, pauses, and
    /// returns true; false when the thread stops first. A newer call replaces
    /// an older one, which returns false.
    func pause(atFrame frame: UInt64) async -> Bool {
        await withCheckedContinuation { (waiter: CheckedContinuation<Bool, Never>) in
            let (previous, rejected) = mailbox.withLock { m -> (CheckedContinuation<Bool, Never>?, Bool) in
                if m.finished || m.stopRequested { return (nil, true) }
                let previous = m.breakpoint?.waiter
                m.breakpoint = (frame, waiter)
                return (previous, false)
            }
            previous?.resume(returning: false)
            if rejected {
                waiter.resume(returning: false)
            } else {
                wakeup.signal()
            }
        }
    }

    /// Asks the thread to finish and waits until the core is gone.
    func stop() async {
        await withCheckedContinuation { (done: CheckedContinuation<Void, Never>) in
            let alreadyFinished = mailbox.withLock { m -> Bool in
                if m.finished { return true }
                m.stopRequested = true
                m.finishWaiters.append(done)
                return false
            }
            if alreadyFinished {
                done.resume()
            } else {
                wakeup.signal()
            }
        }
    }

    // MARK: Thread body

    private static func now() -> UInt64 { DispatchTime.now().uptimeNanoseconds }

    private func main(configuration: EmulatorConfiguration, kind: CoreKind,
                      started: CheckedContinuation<Void, any Error>) {
        do {
            try runCore(configuration: configuration, kind: kind, started: started)
        } catch {
            finish()
            started.resume(throwing: error)
            return
        }
        // runCore has returned, so the core is gone (EmulatorCore.deinit
        // terminated it on this thread) before anyone hears of the stop.
        finish()
    }

    private func runCore(configuration: EmulatorConfiguration, kind: CoreKind,
                         started: CheckedContinuation<Void, any Error>) throws {
        let context = EmulationContext(core: try EmulatorCore(configuration: configuration, kind: kind),
                                       frameStore: frameStore)
        started.resume()
        loop(context)
    }

    private func loop(_ context: EmulationContext) {
        let core = context.core
        let deliverFlips = ProcessInfo.processInfo.environment["NP2A_RS_FLIPS"] == "1"
        var pacer = FramePacer()
        var trace = PacingTrace()
        let writeTrace = trace.enabled ? FrameWriteTrace() : nil
        var meter = SpeedMeter()
        var status = EmulationStatus()
        var lastDriveBits: UInt32 = .max
        var wasPaused = false
        var silent = false

        context.publishFrame()
        while true {
            let (commands, paused, stopping, mode, audioTarget) = mailbox.withLock { m in
                let taken = m.commands
                m.commands.removeAll(keepingCapacity: true)
                return (taken, m.paused, m.stopRequested, m.speedMode, m.audioTarget)
            }
            // Switch at a frame boundary, before processing the key or
            // button that ends fast forward (including while paused).
            if silent != (mode == .untilInput) {
                silent = mode == .untilInput
                core.setAudioFastForward(silent)
            }
            for command in commands {
                command.run(context)
            }
            if context.scheduleInvalid {
                trace.drops.invalidate()
                pacer.invalidate()
                meter.restartWindow()
                context.scheduleInvalid = false
            }
            if (paused || stopping) && context.publisher.pending { context.publishFrame() }
            if stopping { break }

            if !paused, let reached = takeBreakpoint(reachedAt: core.frameCount) {
                // Paused exactly at the requested frame count.
                if context.publisher.pending { context.publishFrame() }
                reached.resume(returning: true)
                continue
            }

            if paused {
                if !wasPaused || context.statusDirty {
                    wasPaused = true
                    status = makeStatus(context, previous: status, meter: meter, pacer: pacer)
                    onEvent(self, .status(status))
                }
                wakeup.wait()
                continue
            }
            if wasPaused {
                wasPaused = false
                trace.drops.invalidate()
                pacer.resume(now: Self.now())
                meter.restartWindow()
            }

            if mode == .normal {
                let delay = pacer.delay(now: Self.now())
                if delay > 0 {
                    _ = wakeup.wait(timeout: .now() + .nanoseconds(Int(min(delay, Self.maxSleep))))
                    continue
                }
            }

            let frameStart = Self.now()
            let timing = trace.enabled && mode == .normal
            let queued = timing ? EmulatorCore.audioAvailable : 0
            let cpuStart = timing ? clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) : 0
            let before = core.emulatedTimeNanoseconds
            var flipped = false
            if deliverFlips && mode == .normal {
                let store = context.frameStore
                let beforeFlips = store.flips
                core.runFrame(deliveringFlipsTo: store)
                flipped = store.flips != beforeFlips
            } else {
                core.runFrame()
            }
            let cpuDone = timing ? clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) : 0
            let coreDone = timing ? Self.now() : 0
            let write = timing ? writeTrace : nil
            write?.times = .init()
            var publication = PacingTrace.Publication()
            let duration = core.emulatedTimeNanoseconds &- before

            var sizeChanged = false
            try? core.withPresentationFramebuffer { fb in
                if timing {
                    publication.ready = Self.now()
                    publication.dirty = fb.isDirty
                }
                sizeChanged = fb.sizeChanged || fb.width != status.screenWidth || fb.height != status.screenHeight
                context.publisher.offer(fb, mode: mode, at: frameStart, sizeChanged: sizeChanged,
                                        flipped: flipped, trace: write)
            }
            if timing { publication.offered = Self.now() }
            while let message = core.pollMessage() {
                if timing { publication.messages += 1 }
                onEvent(self, .message(message))
            }

            let finished = Self.now()
            if mode == .normal {
                if let write {
                    publication.cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) &- cpuDone
                    publication.flipped = flipped
                    publication.resized = sizeChanged
                    publication.write = write.times
                    trace.record(frame: core.frameCount, deadline: pacer.deadline, start: frameStart,
                                 coreDone: coreDone, cpu: cpuDone &- cpuStart, end: finished, before: queued,
                                 target: audioTarget, publication: publication)
                }
                pacer.frameCompleted(frameStart: frameStart, now: finished, frameDuration: duration,
                                     audioFill: audioTarget > 0 ? EmulatorCore.audioAvailable : nil,
                                     audioTarget: audioTarget)
            } else {
                pacer.invalidate()
            }
            let measured = meter.record(frameDuration: duration, now: finished)
            let driveBits = core.driveStatus.rawValue
            if measured || sizeChanged || context.statusDirty || driveBits != lastDriveBits {
                lastDriveBits = driveBits
                status = makeStatus(context, previous: status, meter: meter, pacer: pacer)
                onEvent(self, .status(status))
            }
        }
        if silent { core.setAudioFastForward(false) }
        trace.finish()
        // Commands that arrived with the stop request never run.
        let leftovers = mailbox.withLock { m in
            let taken = m.commands
            m.commands.removeAll()
            return taken
        }
        for command in leftovers {
            command.cancel()
        }
    }

    /// Pauses and hands out the breakpoint waiter when frameCount has reached
    /// the breakpoint.
    private func takeBreakpoint(reachedAt frameCount: UInt64) -> CheckedContinuation<Bool, Never>? {
        mailbox.withLock { m -> CheckedContinuation<Bool, Never>? in
            guard let breakpoint = m.breakpoint, frameCount >= breakpoint.frame else { return nil }
            m.breakpoint = nil
            m.paused = true
            return breakpoint.waiter
        }
    }

    private func makeStatus(_ context: EmulationContext, previous: EmulationStatus,
                            meter: SpeedMeter, pacer: FramePacer) -> EmulationStatus {
        let core = context.core
        context.statusDirty = false
        var status = previous
        status.frameCount = core.frameCount
        status.emulatedNanoseconds = core.emulatedTimeNanoseconds
        status.driveStatus = core.driveStatus
        status.floppies = (0..<4).map { core.floppyState(drive: $0) }
        status.cdDrive = core.cdDrive
        status.romLoadStatus = core.romLoadStatus
        status.cdPath = core.cdPath
        let size = context.frameStore.size
        status.screenWidth = size.width
        status.screenHeight = size.height
        status.speed = meter.speed
        status.framesPerSecond = meter.framesPerSecond
        status.resyncCount = pacer.resyncCount
        status.rsStatus = core.rsStatus
        let midi = try? core.midiStatus()
        status.midi = midi.map(MIDISummary.init) ?? MIDISummary()
        status.midiBytes = midi?.bytes ?? 0
        return status
    }

    private func finish() {
        let (waiters, pending, breakpoint) = mailbox.withLock { m in
            m.finished = true
            let w = m.finishWaiters
            let p = m.commands
            let b = m.breakpoint?.waiter
            m.finishWaiters.removeAll()
            m.commands.removeAll()
            m.breakpoint = nil
            return (w, p, b)
        }
        for command in pending {
            command.cancel()
        }
        breakpoint?.resume(returning: false)
        onEvent(self, .stopped)
        for waiter in waiters {
            waiter.resume()
        }
    }
}

/// Observe latency trims at frame boundaries. Render callbacks and the
/// emulation thread run independently. An unchanged counter is evidence
/// about the sampled interval, not the timing of a particular callback.
struct AudioDropTrace {
    struct Event {
        let frame, end, interval, unchanged, dropped: UInt64
        let previousQueued, queued, target: Int
    }

    private struct Point {
        let frame, end, rendered, dropped: UInt64
        let queued, target: Int
    }

    private var previous: Point?
    private var since: UInt64 = 0
    private(set) var events: [Event] = []

    mutating func invalidate() {
        previous = nil
    }

    mutating func record(frame: UInt64, end: UInt64, rendered: UInt64, dropped: UInt64,
                         queued: Int, target: Int) {
        let last = previous
        previous = Point(frame: frame, end: end, rendered: rendered, dropped: dropped,
                         queued: queued, target: target)
        guard let last, frame > last.frame, frame - last.frame == 1, end >= last.end,
              target > 0, target == last.target,
              rendered >= last.rendered, dropped >= last.dropped else {
            since = end
            return
        }
        let unchanged = last.end - since
        if rendered != last.rendered { since = end }
        guard dropped > last.dropped else { return }
        let event = Event(frame: frame, end: end, interval: end - last.end, unchanged: unchanged,
                          dropped: dropped - last.dropped, previousQueued: last.queued,
                          queued: queued, target: target)
        // Keep the first twelve observations and the largest later one.
        if events.count < 13 {
            events.append(event)
        } else if event.dropped > events[12].dropped {
            events[12] = event
        }
    }
}

/// Optional diagnosis for the signed app. No printing during playback, guest
/// addresses or image data. Retain only the worst time in each phase and a
/// bounded sample of callbacks where the audio queue actually ran dry.
private struct PacingTrace {
    let enabled = ProcessInfo.processInfo.environment["NP2A_TRACE_PACING"] == "1"
    struct Publication {
        var ready: UInt64 = 0
        var offered: UInt64 = 0
        var dirty = false
        var messages = 0
        var cpu: UInt64 = 0
        var write = FrameWriteTrace.Times()
        var flipped = false
        var resized = false
    }
    private struct Sample {
        let start, coreDone, end: UInt64
        let publication: Publication
        let frame: UInt64
        let late, run, cpu, publish: UInt64
        let before, queued, target: Int
        let underruns, gap: UInt64
        // Includes worker synchronization and I/O as well as preemption.
        var offThread: UInt64 { run - min(run, cpu) }
    }
    private var worstLate: Sample?
    private var worstRun: Sample?
    private var worstCPU: Sample?
    private var worstWait: Sample?
    private var worstPublish: Sample?
    private var worstAudio: Sample?
    private var largestGap: UInt64 = 0
    private var audio: [Sample] = []
    private var lastUnderruns: UInt64 = 0
    var drops = AudioDropTrace()

    mutating func record(frame: UInt64, deadline: UInt64?, start: UInt64,
                         coreDone: UInt64, cpu: UInt64, end: UInt64, before: Int, target: Int,
                         publication: Publication) {
        let stats = NP2AAudioRenderGetStats()
        let underruns = stats.underruns
        let sample = Sample(start: start, coreDone: coreDone, end: end, publication: publication,
                            frame: frame, late: start - min(start, deadline ?? start),
                            run: coreDone - start, cpu: cpu, publish: end - coreDone,
                            before: before, queued: EmulatorCore.audioAvailable, target: target,
                            underruns: underruns, gap: underruns - min(underruns, lastUnderruns))
        drops.record(frame: frame, end: end, rendered: stats.renderedFrames, dropped: stats.droppedFrames,
                     queued: sample.queued, target: target)
        if worstLate == nil || sample.late > (worstLate?.late ?? 0) { worstLate = sample }
        if sample.run > (worstRun?.run ?? 0) { worstRun = sample }
        if sample.cpu > (worstCPU?.cpu ?? 0) { worstCPU = sample }
        if sample.offThread > (worstWait?.offThread ?? 0) { worstWait = sample }
        if sample.publish > (worstPublish?.publish ?? 0) { worstPublish = sample }
        if sample.gap > 0 {
            if audio.count < 12 { audio.append(sample) }
            // A long load can fill the first twelve slots with silence.
            if sample.gap > largestGap {
                worstAudio = sample
                largestGap = sample.gap
            }
        }
        lastUnderruns = sample.underruns
    }

    func finish() {
        guard enabled else { return }
        for event in drops.events {
            print("NP2A_AUDIO_DROP", event.frame, event.end, event.interval, event.unchanged,
                  event.previousQueued, event.queued, event.target, event.dropped)
        }
        // The Windows 2000 replay tool also needs scan and flip events.
        let rs = ProcessInfo.processInfo.environment["NP2A_RS_TRACE_PACING"] == "1"
        for sample in [worstLate, worstRun, worstCPU, worstWait, worstPublish, worstAudio].compactMap({ $0 }) + audio {
            let p = sample.publication
            let w = p.write
            if rs {
                print("NP2A_PACING", sample.frame, sample.late, sample.run, sample.cpu, sample.publish,
                      sample.before, sample.queued, sample.target, sample.underruns)
                print("NP2A_PUBLICATION", sample.frame, sample.start, sample.coreDone, sample.end, p.cpu,
                      p.ready, p.offered, w.start ?? 0, w.acquired ?? 0, w.released ?? 0, w.scanned ?? 0,
                      w.logged ?? 0, p.flipped ? 1 : 0, p.dirty ? 1 : 0, p.resized ? 1 : 0, p.messages)
            } else {
                print("NP2A_PACING", sample.frame, sample.late, sample.run, sample.publish,
                      sample.queued, sample.target, sample.underruns)
                print("NP2A_PUBLICATION", sample.frame, sample.start, sample.coreDone, sample.end,
                      sample.cpu, p.cpu, p.ready, p.offered, w.start ?? 0, w.acquired ?? 0, w.released ?? 0,
                      p.dirty ? 1 : 0, p.resized ? 1 : 0, p.messages, sample.before, sample.gap)
            }
        }
    }
}
