//
// EmulatorSession.swift: the emulator as the app sees it.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Observation

/// Errors of the session itself (the core's own errors are EmulatorError).
public enum EmulatorSessionError: Error, Equatable, Sendable {
    /// The emulator is not running (start it first).
    case notRunning
    /// The emulator is already running.
    case alreadyRunning
    /// The command was dropped because the emulator stopped.
    case cancelled
}

/// Run state of the session.
public enum SessionRunState: String, Sendable {
    case stopped, running, paused
}

/// Size of the emulated screen in pixels.
public struct ScreenSize: Sendable, Hashable {
    public var width: Int
    public var height: Int
    public init(width: Int, height: Int) {
        self.width = width
        self.height = height
    }
    public static let pc98 = ScreenSize(width: 640, height: 400)
}

/// The single emulator instance of the process.
///
/// The core runs on a dedicated emulation thread (EmulationThread) that makes
/// every emulation-thread call of the facade. This object lives on the main
/// actor, mirrors the core's state as observable properties and sends
/// commands (disk changes, resets, states, settings) to the thread; each
/// command is an async call that returns when the thread has carried it out.
/// Audio output and presentation are separate objects that read the core's
/// audio queue and this session's frame store; the session runs without them
/// (tests, tools).
@MainActor
@Observable
public final class EmulatorSession {
    // MARK: Observable state

    public private(set) var runState: SessionRunState = .stopped
    /// The four floppy drives.
    public private(set) var floppies: [FloppyDriveState] = Array(repeating: FloppyDriveState(), count: 4)
    /// Access lamps and insertion bits of the drives.
    public private(set) var driveStatus = DriveStatus(rawValue: 0)
    /// IDE unit of the CD-ROM drive, nil if the machine has none.
    public private(set) var cdDrive: Int?
    /// The latest report from this machine only.
    public private(set) var romLoadStatus: ROMLoadStatus?
    /// Image in the CD-ROM drive.
    public private(set) var cdPath: String?
    /// Actual RS execution paths, sampled on the emulation thread.
    public private(set) var rsStatus: RSStatus?
    /// A menu binding independent of the continuously changing CPU counters.
    public private(set) var textTransfer: RSTextTransfer?
    /// Emulated speed relative to real time (1 = 100 %).
    public private(set) var speed: Double = 0
    /// Emulated frames per host second.
    public private(set) var framesPerSecond: Double = 0
    /// Frames run since the core started.
    public private(set) var frameCount: UInt64 = 0
    /// Emulated time since the core started, in nanoseconds.
    public private(set) var emulatedNanoseconds: UInt64 = 0
    /// Size of the emulated screen.
    public private(set) var screenSize = ScreenSize.pc98
    /// The most recent core messages, oldest first (at most 50).
    public private(set) var recentMessages: [EmulatorMessage] = []
    /// Core messages not yet shown to the user, oldest first.
    public private(set) var pendingMessages: [EmulatorMessage] = []
    /// Times the pacer gave up on catching up (host too slow).
    public private(set) var resyncCount = 0
    /// The MIDI output: the SoundFont's state and title, and the boards and
    /// ports (MIDIStatus without the values that change with every note).
    public private(set) var midi = MIDISummary()
    /// Bytes accepted from the guest since startup. Keep this separate
    /// so ordinary observers of the bank and ports don't see every note.
    public private(set) var midiBytes: UInt64 = 0
    /// Why the audio output could not start (the session runs silently).
    public private(set) var audioError: (any Error)?
    /// Speed mode of the emulation loop.
    public var speedMode: SpeedMode = .normal {
        didSet {
            audio?.fastForwarding = speedMode == .untilInput
            thread?.setSpeedMode(speedMode)
        }
    }

    /// End a one-shot fast forward before forwarding the event itself.
    /// The ordinary No Wait setting and the user's mute preference survive.
    public func resumeOnInput() {
        if speedMode == .untilInput { speedMode = .normal }
    }

    /// Version string of the bundled NP2kai core (both machine types' cores
    /// are built from the same upstream source).
    public nonisolated static var coreVersion: String { EmulatorCore.coreVersion(kind: .pc9821) }

    // MARK: Collaborators

    /// The latest frame, for the renderer and screenshots.
    public nonisolated let frameStore = FrameStore()
    /// Audio output, when started with audio.
    public private(set) var audio: AudioOutput?
    /// The configuration the core was started with.
    public private(set) var configuration: EmulatorConfiguration?
    /// The machine type of the core the session runs, or ran last (before
    /// the first start: the PC-9821 machine).
    public private(set) var kind: CoreKind = .pc9821

    @ObservationIgnored private var thread: EmulationThread?
    /// The options of the audio output (nil: no audio output): those start()
    /// was given, then the live ones of the output (volume, mute) whenever
    /// a reset replaces it. An output that failed to start is retried at the
    /// next reset.
    @ObservationIgnored private var audioOptions: AudioOutput.Options?
    /// The last setSoundFont call; the next one waits for it.
    @ObservationIgnored private var soundFontCall: Task<Void, Never>?

    /// The audio queue level the emulation thread paces for, in frames
    /// (0: no audio output); for tests and self-tests.
    public var audioTargetFrames: Int { thread?.audioTarget ?? 0 }
    /// The options the next audio output starts with (nil: no audio
    /// output); for tests.
    var pendingAudioOptions: AudioOutput.Options? { audioOptions }

    public init() {}

    // MARK: Lifecycle

    /// Starts the core on the emulation thread.
    ///
    /// - Parameters:
    ///   - configuration: core configuration (base directory, model, ...).
    ///   - kind: the machine type, and so the core, to run.
    ///   - audio: start an audio output after the core is up. When the audio
    ///     device fails, the session runs on without sound and reports it
    ///     as a message.
    ///   - paused: start paused.
    public func start(configuration: EmulatorConfiguration, kind: CoreKind, audio: AudioOutput.Options? = .init(),
                      paused: Bool = false) async throws {
        guard thread == nil else { throw EmulatorSessionError.alreadyRunning }
        let thread = EmulationThread(frameStore: frameStore, paused: paused, speedMode: speedMode) { [weak self] sender, event in
            // Main queue: strictly in order, unlike separate Tasks.
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    // A new machine may already be running by the time
                    // the previous one's final status or stop arrives.
                    guard let self, self.thread === sender else { return }
                    self.handle(event)
                }
            }
        }
        self.thread = thread
        // Set before the core starts, so that a volume or mute set while it
        // starts reaches the output.
        audioOptions = audio
        do {
            try await thread.start(configuration: configuration, kind: kind)
        } catch {
            if self.thread === thread { didStop() }
            throw error
        }
        guard self.thread === thread else { throw EmulatorSessionError.cancelled }
        self.configuration = configuration
        self.kind = kind
        runState = paused ? .paused : .running
        if audioOptions != nil {
            let rate = try await perform { $0.audioSampleRate }
            guard self.thread === thread else { throw EmulatorSessionError.cancelled }
            startAudio(sampleRate: rate, thread: thread)
        }
    }

    /// Starts an audio output at the core's sample rate with audioOptions,
    /// replacing any output there is, and points the pacer at its queue
    /// level; on failure the session runs silently and reports the error in
    /// audioError.
    private func startAudio(sampleRate: Int, thread: EmulationThread) {
        if let audio {
            audioOptions = audio.options
        }
        stopAudio(thread: thread)
        guard let options = audioOptions else { return }
        let output = AudioOutput(sampleRate: sampleRate, options: options)
        output.fastForwarding = speedMode == .untilInput
        do {
            try output.start()
            audio = output
            audioError = nil
            thread.setAudioTarget(output.targetQueuedFrames)
        } catch {
            audio = nil
            audioError = error
            thread.setAudioTarget(0)
        }
    }

    /// Sets the volume of the audio output (0...1), now and for the outputs
    /// that later resets start: a reset stops the output while it waits for
    /// the core and starts a new one afterwards, and a volume set meanwhile
    /// goes to the new one. Does nothing when the session has no audio.
    public func setAudioVolume(_ volume: Float) {
        let volume = min(max(volume, 0), 1)
        audioOptions?.volume = volume
        audio?.volume = volume
    }

    /// Mutes or unmutes the audio output, now and for the outputs that
    /// later resets start (see setAudioVolume(_:)).
    public func setAudioMuted(_ muted: Bool) {
        audioOptions?.isMuted = muted
        audio?.isMuted = muted
    }

    /// Stops the audio output and the pacer's audio target.
    private func stopAudio(thread: EmulationThread?) {
        audio?.stop()
        audio = nil
        thread?.setAudioTarget(0)
    }

    /// Stops audio, then the core (which saves its settings if the
    /// configuration says so). Returns when the core is gone.
    public func stop() async {
        stopAudio(thread: thread)
        audioOptions = nil
        guard let thread else { return }
        await thread.stop()
        if self.thread === thread { didStop() }
    }

    private func didStop() {
        thread = nil
        resumeOnInput()
        soundFontCall = nil
        stopAudio(thread: nil)
        audioOptions = nil
        runState = .stopped
        romLoadStatus = nil
        speed = 0
        rsStatus = nil
        textTransfer = nil
        framesPerSecond = 0
        midi = MIDISummary()
        midiBytes = 0
    }

    public var isRunning: Bool { runState != .stopped }

    public func pause() {
        guard let thread, runState == .running else { return }
        thread.setPaused(true)
        EmulatorCore.releaseAllKeys()
        runState = .paused
    }

    public func resume() {
        guard let thread, runState == .paused else { return }
        thread.setPaused(false)
        runState = .running
    }

    public func togglePause() {
        if runState == .running { pause() } else { resume() }
    }

    /// Lets the machine run until the core has run frame frames in total and
    /// pauses it exactly there (runState becomes .paused; unlike pause(),
    /// held keys stay down), for scripted input and screenshots at exact
    /// frames. Returns at once when that frame has passed; while the session
    /// is paused it waits for resume(). Returns false when the session
    /// stops first or a later call replaces this one.
    public func pause(atFrame frame: UInt64) async -> Bool {
        guard let thread, runState != .stopped else { return false }
        let reached = await thread.pause(atFrame: frame)
        if reached, self.thread === thread {
            runState = .paused
        }
        return reached
    }

    // MARK: Commands

    /// Runs body on the emulation thread with the core and returns its
    /// result. Do not let the core escape the closure.
    public func perform<T: Sendable>(_ body: @escaping @Sendable (EmulatorCore) throws -> T) async throws -> T {
        try await performInContext { try body($0.core) }
    }

    func performInContext<T: Sendable>(_ body: @escaping @Sendable (EmulationContext) throws -> T) async throws -> T {
        guard let thread else { throw EmulatorSessionError.notRunning }
        return try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<T, any Error>) in
            thread.enqueue(EmulationCommand(
                run: { context in
                    context.statusDirty = true
                    continuation.resume(with: Result { try body(context) })
                },
                cancel: { continuation.resume(throwing: EmulatorSessionError.cancelled) }))
        }
    }

    /// Resets the machine (applies reset-requiring settings).
    ///
    /// The reset can change the core's sample rate (the SampleHz setting),
    /// so the audio output stops for it and starts again at the core's rate
    /// afterwards, with the same volume and mute; the pacer's target follows.
    public func reset() async throws {
        guard let thread else { throw EmulatorSessionError.notRunning }
        if let audio {
            audioOptions = audio.options
        }
        stopAudio(thread: thread)
        let rate = try await performInContext { context in
            context.core.reset()
            context.scheduleInvalid = true
            return context.core.audioSampleRate
        }
        // The session may have stopped or started again meanwhile. Another
        // reset may have overlapped this one (Reset clicked twice): then the
        // later one to get here replaces the output the earlier one started.
        guard self.thread === thread else { return }
        startAudio(sampleRate: rate, thread: thread)
    }

    public func insertFloppy(drive: Int, url: URL, readOnly: Bool = false) async throws {
        try await perform { try $0.insertFloppy(drive: drive, url: url, readOnly: readOnly) }
    }

    public func ejectFloppy(drive: Int) async throws {
        try await perform { try $0.ejectFloppy(drive: drive) }
    }

    /// Configures a hard disk slot (takes effect on the next reset).
    public func setHardDisk(_ slot: DiskSlot, url: URL?) async throws {
        try await perform { try $0.setHardDisk(slot, url: url) }
    }

    public func hardDiskPath(_ slot: DiskSlot) async throws -> String? {
        try await perform { $0.hardDiskPath(slot) }
    }

    /// Inserts a CD-ROM image, or ejects the disc with nil.
    public func setCD(url: URL?) async throws {
        try await perform { try $0.setCD(url: url) }
    }

    // MARK: MIDI

    /// The MIDI output: SoundFont, boards, ports and synthesizers.
    public func midiStatus() async throws -> MIDIStatus {
        try await perform { try $0.midiStatus() }
    }

    /// MIDI panic: every MIDI port gets a MIDI reset (np2a_midi_panic).
    public func midiPanic() async throws {
        try await perform { try $0.midiPanic() }
    }

    /// Changes the SoundFont of the running machine (sf2_file); nil removes
    /// it. The file is opened and checked off the emulation thread, then
    /// installed between two frames, so no frame waits for the file; what
    /// the MIDI ports play goes on with the new SoundFont.
    ///
    /// Calls are serialized for each machine. A machine switch cancels
    /// the old machine's outstanding requests. A failed open or install
    /// leaves the current bank playing.
    @discardableResult
    public func setSoundFont(_ url: URL?) async throws -> MIDIStatus {
        guard let thread, isRunning else { throw EmulatorSessionError.notRunning }
        let previous = soundFontCall
        let call = Task { [kind] () async throws -> MIDIStatus in
            await previous?.value
            guard self.thread === thread else { throw EmulatorSessionError.cancelled }
            let handle: SoundFontHandle?
            if let url {
                handle = try await Task.detached(priority: .userInitiated) {
                    try EmulatorCore.openSoundFont(at: url, kind: kind)
                }.value
            } else {
                handle = nil
            }
            // An install consumes the handle. A failed open, a switch or
            // a cancelled command can leave it for us to close.
            defer { handle?.close() }
            guard self.thread === thread else { throw EmulatorSessionError.cancelled }
            if let handle, handle.info.state != .loaded {
                throw SoundFontError(info: handle.info)
            }
            let status = try await self.perform { try $0.installSoundFont(handle) }
            guard self.thread === thread else { throw EmulatorSessionError.cancelled }
            // The file selection changes as soon as this call completes.
            // Publish its title at the same time, before the next status tick.
            self.midi = MIDISummary(status)
            self.midiBytes = status.bytes
            return status
        }
        soundFontCall = Task { _ = try? await call.value }
        let status = try await call.value
        guard self.thread === thread else { throw EmulatorSessionError.cancelled }
        return status
    }

    public func saveState(to url: URL) async throws {
        _ = try await saveStateAndReadImages(to: url)
    }

    public func loadState(from url: URL) async throws {
        _ = try await loadStateAndReadDrives(from: url)
    }

    // Capture the media as part of the same command. The UI status may
    // still describe the previous disk, especially when the core is paused.
    func saveStateAndReadImages(to url: URL) async throws -> [EmulatorCore.ImageInUse] {
        try await perform { core in
            try core.saveState(to: url)
            return (try? core.imagesInUse()) ?? []
        }
    }

    func loadStateAndReadDrives(from url: URL) async throws -> (floppies: [FloppyDriveState], cd: String?) {
        try await performInContext { context in
            try context.core.loadState(from: url)
            context.publishFrame()
            context.scheduleInvalid = true
            return ((0..<4).map { context.core.floppyState(drive: $0) }, context.core.cdPath)
        }
    }

    public func setting(_ key: String) async throws -> String? {
        try await perform { $0.setting(key) }
    }

    /// Reads several settings at once.
    public func settings(_ keys: [String]) async throws -> [String: String] {
        try await perform { core in
            var values: [String: String] = [:]
            for key in keys {
                if let value = core.setting(key) { values[key] = value }
            }
            return values
        }
    }

    public func setSetting(_ key: String, to value: String) async throws {
        try await perform { try $0.setSetting(key, to: value) }
    }

    /// Writes np2a.ini now.
    public func saveSettings() async throws {
        try await perform { try $0.saveSettings() }
    }

    /// Whether the core writes np2a.ini when it stops.
    public func setSavesSettingsOnStop(_ save: Bool) async throws {
        try await perform { $0.setSavesSettingsOnStop(save) }
    }

    /// Every core setting with its value, default and description, in one
    /// hop to the emulation thread.
    public func settingDescriptors() async throws -> [SettingDescriptor] {
        try await perform { core in
            let catalog = CoreCatalog(core.kind)
            return catalog.keys.compactMap { key in
                guard let info = catalog.info(key),
                      let value = core.setting(key),
                      let defaultValue = catalog.defaultValue(key) else { return nil }
                return SettingDescriptor(key: key, value: value, defaultValue: defaultValue, info: info)
            }
        }
    }

    /// Only the owner thread may switch execution services.
    public func selectRSBackend(_ mode: RSBackend) async throws {
        try await perform { core in _ = try core.selectRSBackend(mode) }
    }

    /// Index into the running core's `CoreCatalog.cpuPresets` of the preset the CPUID
    /// settings match, or nil (custom).
    public func currentCPUPreset() async throws -> Int? {
        try await perform { $0.currentCPUPreset }
    }

    /// Sets the CPUID settings to a preset (takes effect at the next reset).
    public func applyCPUPreset(_ index: Int) async throws {
        try await perform { try $0.applyCPUPreset(index) }
    }

    /// The virtual calendar.
    public func calendar() async throws -> EmulatorDateTime {
        try await perform { try $0.calendar() }
    }

    /// Sets the virtual calendar.
    public func setCalendar(_ dateTime: EmulatorDateTime) async throws {
        try await perform { try $0.setCalendar(dateTime) }
    }

    /// Runs frames back to back on the emulation thread, without pacing
    /// (for tests and tools; works while paused).
    public func runFrames(_ count: Int) async throws {
        try await performInContext { $0.runFrames(count) }
    }

    /// Reads guest memory (for tests).
    public func readMemory(address: UInt32, count: Int) async throws -> [UInt8] {
        try await perform { try $0.readMemory(address: address, count: count) }
    }

    /// Waits until at least `frames` frames have run (polling the status).
    public func waitForFrames(_ frames: UInt64, timeout: Duration = .seconds(30)) async -> Bool {
        let clock = ContinuousClock()
        let deadline = clock.now + timeout
        while frameCount < frames {
            if clock.now >= deadline || runState == .stopped { return false }
            try? await Task.sleep(for: .milliseconds(20))
        }
        return true
    }

    // MARK: Messages

    /// Removes and returns the oldest message not yet shown.
    public func takePendingMessage() -> EmulatorMessage? {
        pendingMessages.isEmpty ? nil : pendingMessages.removeFirst()
    }

    /// Adds a message from the frontend to the same queue as the core's.
    public func appendMessage(_ message: EmulatorMessage) {
        recentMessages.append(message)
        if recentMessages.count > 50 {
            recentMessages.removeFirst(recentMessages.count - 50)
        }
        pendingMessages.append(message)
    }

    // MARK: Events from the emulation thread

    private func handle(_ event: EmulationEvent) {
        switch event {
        case .status(let status):
            apply(status)
        case .message(let message):
            appendMessage(message)
        case .stopped:
            didStop()
        }
    }

    private func apply(_ status: EmulationStatus) {
        // Assign only changes, so that observers are not woken needlessly.
        if floppies != status.floppies { floppies = status.floppies }
        if driveStatus != status.driveStatus { driveStatus = status.driveStatus }
        if cdDrive != status.cdDrive { cdDrive = status.cdDrive }
        if romLoadStatus != status.romLoadStatus { romLoadStatus = status.romLoadStatus }
        if cdPath != status.cdPath { cdPath = status.cdPath }
        if rsStatus != status.rsStatus { rsStatus = status.rsStatus }
        if textTransfer != status.rsStatus?.textTransfer { textTransfer = status.rsStatus?.textTransfer }
        if speed != status.speed { speed = status.speed }
        if framesPerSecond != status.framesPerSecond { framesPerSecond = status.framesPerSecond }
        frameCount = status.frameCount
        emulatedNanoseconds = status.emulatedNanoseconds
        if status.screenWidth > 0, status.screenHeight > 0 {
            let size = ScreenSize(width: status.screenWidth, height: status.screenHeight)
            if size != screenSize { screenSize = size }
        }
        if resyncCount != status.resyncCount { resyncCount = status.resyncCount }
        if midi != status.midi { midi = status.midi }
        if midiBytes != status.midiBytes { midiBytes = status.midiBytes }
    }
}
