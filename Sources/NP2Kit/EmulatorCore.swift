//
// EmulatorCore.swift: Swift wrapper over the NP2A C facade (NP2A.h).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Core

/// Errors reported by the emulator core.
public enum EmulatorError: Error, Equatable, Sendable {
    case invalidArgument
    case invalidState
    case io
    case failed

    init?(_ result: np2a_result) {
        switch result {
        case NP2A_OK: return nil
        case NP2A_ERROR_INVALID_ARGUMENT: self = .invalidArgument
        case NP2A_ERROR_STATE: self = .invalidState
        case NP2A_ERROR_IO: self = .io
        default: self = .failed
        }
    }

    static func check(_ result: np2a_result) throws {
        if let error = EmulatorError(result) {
            throw error
        }
    }
}

/// Machine model.
public enum MachineModel: Sendable {
    /// PC-9801VX class (PC-9821 features enabled).
    case vx
    /// PC-9801VM class.
    case vm
    /// EPSON PC-286/386 compatible.
    case epson

    var cValue: np2a_model {
        switch self {
        case .vx: NP2A_MODEL_VX
        case .vm: NP2A_MODEL_VM
        case .epson: NP2A_MODEL_EPSON
        }
    }
}

/// Settings for starting the emulator. nil means "keep the value from
/// np2a.ini (or the core default)".
public struct EmulatorConfiguration: Sendable {
    /// Directory for np2a.ini, ROM, font and state files. Must exist.
    public var baseDirectory: URL
    public var model: MachineModel?
    /// CPU clock multiplier (base clock 2.4576 MHz x multiplier).
    public var cpuMultiplier: UInt32?
    /// Extended memory in MB.
    public var memoryMB: UInt32?
    /// 11025, 22050, 44100, 48000, 88200 or 96000.
    public var sampleRate: UInt32?
    /// Read np2a.ini at start.
    public var loadSettings: Bool = true
    /// Write np2a.ini when the emulator is shut down.
    public var saveSettings: Bool = false
    /// Derive the core's clocks from emulated time so that runs repeat
    /// exactly (for tests).
    public var deterministic: Bool = false

    public init(baseDirectory: URL) {
        self.baseDirectory = baseDirectory
    }
}

/// A message from the core, such as a disk image error.
public struct EmulatorMessage: Sendable, Equatable {
    public enum Level: Sendable {
        case info, warning, error
    }

    public var level: Level
    public var title: String
    public var text: String
}

/// Hard disk and CD slots.
public enum DiskSlot: Sendable {
    /// IDE (or SASI) unit 0...3. Unit 3 is a CD-ROM drive by default.
    case ide(Int)
    /// SCSI unit 0...3.
    case scsi(Int)

    var cValue: np2a_hdd_slot? {
        switch self {
        case .ide(let n) where (0...3).contains(n):
            return np2a_hdd_slot(rawValue: UInt32(n))
        case .scsi(let n) where (0...3).contains(n):
            return np2a_hdd_slot(rawValue: UInt32(0x20 + n))
        default:
            return nil
        }
    }
}

/// Drive indicator state.
public struct DriveStatus: Sendable, Equatable {
    public var rawValue: UInt32

    public func floppyInserted(_ drive: Int) -> Bool {
        (0..<4).contains(drive) && rawValue & (UInt32(NP2A_DRIVE_FDD0_INSERTED) << UInt32(drive)) != 0
    }

    public func floppyAccess(_ drive: Int) -> Bool {
        (0..<4).contains(drive) && rawValue & (UInt32(NP2A_DRIVE_FDD0_ACCESS) << UInt32(drive)) != 0
    }

    public var hardDiskAccess: Bool { rawValue & UInt32(NP2A_DRIVE_HDD_ACCESS) != 0 }
    public var cdAccess: Bool { rawValue & UInt32(NP2A_DRIVE_CD_ACCESS) != 0 }
}

/// A few PC-98 key codes. Any code 0x00...0x7f can be sent.
public enum PC98Key {
    public static let escape: UInt8 = 0x00
    public static let backspace: UInt8 = 0x0e
    public static let tab: UInt8 = 0x0f
    public static let enter: UInt8 = 0x1c
    public static let space: UInt8 = 0x34
    public static let stop: UInt8 = 0x60
    public static let copy: UInt8 = 0x61
    public static let f1: UInt8 = 0x62
    public static let shift: UInt8 = 0x70
    public static let capsLock: UInt8 = 0x71
    public static let kana: UInt8 = 0x72
    public static let graph: UInt8 = 0x73
    public static let control: UInt8 = 0x74
}

/// The emulated PC-98.
///
/// The upstream core keeps its state in globals, so at most one
/// EmulatorCore exists at a time. Use it from one thread (the emulation
/// thread); the static audio and input members may be used from any thread
/// as documented in NP2A.h.
public final class EmulatorCore {
    /// Width, height and pixels of the current frame. Pixels are 32-bit,
    /// bytes B, G, R, X in memory.
    public struct Framebuffer {
        public var width: Int
        public var height: Int
        public var bytesPerRow: Int
        public var pixels: UnsafeRawBufferPointer
        public var isDirty: Bool
        public var sizeChanged: Bool
    }

    public let configuration: EmulatorConfiguration

    /// Starts the machine and resets it.
    public init(configuration: EmulatorConfiguration) throws {
        self.configuration = configuration
        var cfg = np2a_config()
        np2a_config_init(&cfg)
        if let model = configuration.model {
            cfg.model = model.cValue
        }
        if let value = configuration.cpuMultiplier {
            cfg.cpu_multiplier = value
        }
        if let value = configuration.memoryMB {
            cfg.memory_mb = value
        }
        if let value = configuration.sampleRate {
            cfg.sample_rate = value
        }
        cfg.load_settings = configuration.loadSettings
        cfg.save_settings = configuration.saveSettings
        cfg.deterministic = configuration.deterministic
        let result = configuration.baseDirectory.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            cfg.base_dir = path
            return np2a_initialize(&cfg)
        }
        try EmulatorError.check(result)
    }

    deinit {
        np2a_terminate()
    }

    /// Upstream NP2kai version.
    public static var coreVersion: String { String(cString: np2a_core_version()) }

    // MARK: Running

    /// Hardware reset.
    public func reset() {
        np2a_reset()
    }

    /// Runs one emulated video frame (about 1/56.4 s).
    public func runFrame() {
        np2a_run_frame()
    }

    /// Runs several frames.
    public func run(frames: Int) {
        for _ in 0..<max(frames, 0) {
            np2a_run_frame()
        }
    }

    /// Frames run since start.
    public var frameCount: UInt64 { np2a_frame_count() }

    // MARK: Video

    /// Calls body with the current frame. The pixel buffer is valid only
    /// inside body. Reading clears the dirty and size-changed flags.
    public func withFramebuffer<R>(_ body: (Framebuffer) throws -> R) throws -> R {
        var fb = np2a_framebuffer()
        try EmulatorError.check(np2a_get_framebuffer(&fb))
        guard let base = fb.pixels else { throw EmulatorError.failed }
        let count = Int(fb.bytes_per_row) * Int(fb.height)
        let frame = Framebuffer(
            width: Int(fb.width),
            height: Int(fb.height),
            bytesPerRow: Int(fb.bytes_per_row),
            pixels: UnsafeRawBufferPointer(start: base, count: count),
            isDirty: fb.dirty,
            sizeChanged: fb.size_changed)
        return try body(frame)
    }

    // MARK: Audio

    /// Sample rate of the audio produced by the core.
    public var audioSampleRate: Int { Int(np2a_audio_sample_rate()) }

    /// Fills buffer (interleaved signed 16-bit stereo, 2 * frames values)
    /// from the audio queue, padding with silence. Returns the number of
    /// frames that came from the emulator. Safe on a real-time audio thread.
    public static func pullAudio(into buffer: UnsafeMutablePointer<Int16>, frames: Int) -> Int {
        guard frames > 0 else { return 0 }
        return np2a_audio_pull(buffer, frames)
    }

    /// Stereo frames waiting in the audio queue. Any thread.
    public static var audioAvailable: Int { np2a_audio_available() }

    /// Capacity of the audio queue in stereo frames.
    public static var audioCapacity: Int { np2a_audio_capacity() }

    // MARK: Input (any thread)

    public static func keyDown(_ code: UInt8) { np2a_key_down(code) }
    public static func keyUp(_ code: UInt8) { np2a_key_up(code) }
    public static func releaseAllKeys() { np2a_key_release_all() }
    public static func mouseMove(dx: Int32, dy: Int32) { np2a_mouse_move(dx, dy) }
    public static func mouseButtons(left: Bool, right: Bool) { np2a_mouse_buttons(left, right) }

    public func keyDown(_ code: UInt8) { Self.keyDown(code) }
    public func keyUp(_ code: UInt8) { Self.keyUp(code) }
    public func releaseAllKeys() { Self.releaseAllKeys() }

    // MARK: Drives

    /// Inserts a floppy image into drive 0...3.
    public func insertFloppy(drive: Int, url: URL, readOnly: Bool = false) throws {
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return np2a_fdd_insert(Int32(drive), path, readOnly)
        }
        try EmulatorError.check(result)
    }

    public func ejectFloppy(drive: Int) throws {
        try EmulatorError.check(np2a_fdd_eject(Int32(drive)))
    }

    /// Sets (or clears, with nil) a hard disk image. Takes effect at the next
    /// reset.
    public func setHardDisk(_ slot: DiskSlot, url: URL?) throws {
        guard let cslot = slot.cValue else { throw EmulatorError.invalidArgument }
        guard let url else {
            try EmulatorError.check(np2a_hdd_set(cslot, nil))
            return
        }
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return np2a_hdd_set(cslot, path)
        }
        try EmulatorError.check(result)
    }

    public var driveStatus: DriveStatus { DriveStatus(rawValue: np2a_drive_status()) }

    // MARK: State

    public func saveState(to url: URL) throws {
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return np2a_state_save(path)
        }
        try EmulatorError.check(result)
    }

    public func loadState(from url: URL) throws {
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return np2a_state_load(path)
        }
        try EmulatorError.check(result)
    }

    // MARK: Messages

    /// Takes the oldest queued message from the core.
    public func pollMessage() -> EmulatorMessage? {
        var level = NP2A_MESSAGE_INFO
        var title = [CChar](repeating: 0, count: 256)
        var text = [CChar](repeating: 0, count: 1024)
        let have = title.withUnsafeMutableBufferPointer { t in
            text.withUnsafeMutableBufferPointer { x in
                np2a_poll_message(&level, t.baseAddress, t.count, x.baseAddress, x.count)
            }
        }
        guard have else { return nil }
        let mapped: EmulatorMessage.Level
        switch level {
        case NP2A_MESSAGE_WARNING: mapped = .warning
        case NP2A_MESSAGE_ERROR: mapped = .error
        default: mapped = .info
        }
        return EmulatorMessage(level: mapped, title: Self.string(title), text: Self.string(text))
    }

    // MARK: Settings

    /// Keys of the settings in np2a.ini section [NP2A].
    public static var settingKeys: [String] {
        (0..<np2a_setting_count()).compactMap { index in
            np2a_setting_key(index).map { String(cString: $0) }
        }
    }

    /// Value of a setting as INI text, or nil for an unknown key.
    public func setting(_ key: String) -> String? {
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer { np2a_setting_get(key, $0.baseAddress, $0.count) }
        return result == NP2A_OK ? Self.string(buffer) : nil
    }

    /// Sets a setting from INI text. Most take effect at the next reset.
    public func setSetting(_ key: String, to value: String) throws {
        try EmulatorError.check(np2a_setting_set(key, value))
    }

    /// Writes np2a.ini now.
    public func saveSettings() throws {
        try EmulatorError.check(np2a_settings_save())
    }

    private static func string(_ chars: [CChar]) -> String {
        let bytes = chars.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
        return String(decoding: bytes, as: UTF8.self)
    }
}
