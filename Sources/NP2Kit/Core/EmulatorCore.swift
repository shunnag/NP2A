//
// EmulatorCore.swift: Swift wrapper over the NP2A C facade (NP2A.h).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2AudioRender
import NP2CoreAPI
import Synchronization

/// Errors reported by the emulator core.
public enum EmulatorError: Error, Equatable, Sendable {
    case invalidArgument
    case invalidState
    case io
    case fmgenRequired
    case failed

    init?(_ result: np2a_result) {
        switch result {
        case NP2A_OK: return nil
        case NP2A_ERROR_INVALID_ARGUMENT: self = .invalidArgument
        case NP2A_ERROR_STATE: self = .invalidState
        case NP2A_ERROR_IO: self = .io
        case NP2A_ERROR_FMGEN_REQUIRED: self = .fmgenRequired
        default: self = .failed
        }
    }

    static func check(_ result: np2a_result) throws {
        if let error = EmulatorError(result) {
            throw error
        }
    }
}

/// A saved state, or a resume record, of the other machine type than the
/// one it was to go to: refused before anything is loaded or written. The
/// two cores' states are not interchangeable (EmulatorCore.machineType(of
/// StateAt:)).
public struct MachineTypeMismatch: Error, Equatable, Sendable {
    /// The machine type that was to take the state (the running core's, or
    /// the one a resume file belongs to).
    public var expected: CoreKind
    /// The machine type the state or record is of.
    public var found: CoreKind

    public init(expected: CoreKind, found: CoreKind) {
        self.expected = expected
        self.found = found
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
    /// Directory searched for ROM and font files (bios.rom, font.rom, ...).
    /// nil: the base directory. Must exist.
    public var romDirectory: URL?
    /// Settings set after the core has read np2a.ini and before the machine
    /// runs, followed by a reset so that those applied at a reset count too
    /// (the first use of a machine type: EmulatorLibrary.configuration(for:)).
    /// A value the core rejects keeps the setting as np2a.ini or the default
    /// had it. Empty: nothing is set and there is no extra reset.
    public var initialSettings: [SettingsFile.Entry] = []
    /// nil keeps the process default, including NP2A_RS_ENGINE for tools.
    public var rsBackend: RSBackend?
    /// The SoundFont the machine starts with (sf2_file): a path, or "" for
    /// none, set right after the core has read np2a.ini and before the
    /// machine runs (and before a state is loaded into it), with no reset:
    /// the file is opened then. nil: np2a.ini's value. Ignored by builds
    /// without MIDI output. The app keeps one SoundFont for both machine
    /// types and hands it to whichever core starts.
    public var soundFont: String?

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

/// What a core setting holds and when a change takes effect.
public struct SettingInfo: Sendable, Equatable {
    public enum Kind: Sendable, Equatable {
        case string, bool, unsigned, signed, hex, bytes
    }

    public enum Apply: Sendable, Equatable {
        /// Takes effect at once.
        case live
        /// Takes effect at the next reset.
        case reset
    }

    public var kind: Kind
    /// Bytes of a number, elements of a byte list, longest string in bytes.
    public var size: Int
    /// Range of a number, or of each element of a byte list.
    public var minimum: Int64
    public var maximum: UInt64
    /// The only values a number takes, or empty (any in the range).
    public var choices: [UInt64]
    public var apply: Apply
    /// Dead or without effect in NP2A: kept in np2a.ini, not shown.
    public var hidden: Bool
    /// A file or folder path.
    public var isPath: Bool
    /// The guest changes it too.
    public var guestOwned: Bool
    /// Only the other machine type's core reads it: this core keeps the
    /// value in its section of np2a.ini, but does not use it.
    public var unusedByCore: Bool

    init(_ info: np2a_setting_info, choices: [UInt64]) {
        switch info.kind {
        case NP2A_SETTING_BOOL: kind = .bool
        case NP2A_SETTING_UINT: kind = .unsigned
        case NP2A_SETTING_SINT: kind = .signed
        case NP2A_SETTING_HEX: kind = .hex
        case NP2A_SETTING_BYTES: kind = .bytes
        default: kind = .string
        }
        size = Int(info.size)
        minimum = info.minimum
        maximum = info.maximum
        self.choices = choices
        apply = info.apply == UInt32(NP2A_APPLY_LIVE.rawValue) ? .live : .reset
        hidden = info.flags & UInt32(NP2A_SETTING_HIDDEN) != 0
        isPath = info.flags & UInt32(NP2A_SETTING_PATH) != 0
        guestOwned = info.flags & UInt32(NP2A_SETTING_GUEST_OWNED) != 0
        unusedByCore = info.flags & UInt32(NP2A_SETTING_UNUSED_BY_CORE) != 0
    }
}

/// A core setting with its value and default, as INI text.
public struct SettingDescriptor: Sendable, Equatable {
    public var key: String
    public var value: String
    public var defaultValue: String
    public var info: SettingInfo

    public var isDefault: Bool { value == defaultValue }
}

/// A date and time of the guest's clock.
public struct EmulatorDateTime: Sendable, Equatable {
    public var year: Int
    public var month: Int
    public var day: Int
    public var hour: Int
    public var minute: Int
    public var second: Int

    public init(year: Int, month: Int, day: Int, hour: Int = 0, minute: Int = 0, second: Int = 0) {
        self.year = year
        self.month = month
        self.day = day
        self.hour = hour
        self.minute = minute
        self.second = second
    }

    init(_ value: np2a_datetime) {
        self.init(year: Int(value.year), month: Int(value.month), day: Int(value.day),
                  hour: Int(value.hour), minute: Int(value.minute), second: Int(value.second))
    }

    /// Out-of-range fields become values the facade rejects.
    var cValue: np2a_datetime {
        func byte(_ value: Int) -> UInt8 { UInt8(clamping: value) }
        return np2a_datetime(year: UInt16(clamping: year), month: byte(month), day: byte(day),
                             hour: byte(hour), minute: byte(minute), second: byte(second))
    }
}

/// Hard disk and CD slots.
public enum DiskSlot: Sendable, Hashable {
    /// IDE (or SASI) unit 0...3: primary master, primary slave, secondary
    /// master, secondary slave (np2a.ini HDD1FILE/IDE1TYPE...HDD4FILE/
    /// IDE4TYPE). Unit 1, the primary slave, is a CD-ROM drive by default.
    case ide(Int)
    /// SCSI ID 0...3 (np2a.ini SCSIHDD0...SCSIHDD3).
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

    /// The slots that a list of hard disk images fills, in order. PC-9821:
    /// the IDE units whose type (np2a.ini IDE1TYPE...IDE4TYPE, "1" = hard
    /// disk) is hard disk, from the primary master on, then SCSI IDs 0-3;
    /// with the default settings IDE 0, 2, 3, then SCSI 0-3. PC-9801 (no IDE
    /// controller): the two SASI units, then SCSI IDs 0-3; ideTypes is not
    /// read.
    public static func attachOrder(ideTypes: [String?], kind: CoreKind) -> [DiskSlot] {
        let scsi = (0..<4).map { DiskSlot.scsi($0) }
        switch kind {
        case .pc9821:
            let ide = (0..<4).filter { unit in
                unit < ideTypes.count ? (ideTypes[unit] ?? "1") == "1" : unit != 1
            }
            return ide.map { DiskSlot.ide($0) } + scsi
        case .pc9801:
            return [.ide(0), .ide(1)] + scsi
        }
    }

    /// The np2a.ini keys of the IDE unit types in either machine type (the
    /// PC-9801 core has none: CoreCatalog.ideTypeKeys).
    public static let ideTypeKeys = (1...4).map { "IDE\($0)TYPE" }
    /// The np2a.ini keys of the image paths in either machine type
    /// (HDD1FILE...HDD4FILE, SCSIHDD0...SCSIHDD3; the PC-9801 core has no
    /// HDD3FILE and HDD4FILE: CoreCatalog.imagePathKeys).
    public static let imagePathKeys = (1...4).map { "HDD\($0)FILE" } + (0...3).map { "SCSIHDD\($0)" }
}

/// Files accepted by the running core. The pending settings and the shared
/// folder can both change independently of this snapshot.
public struct ROMLoadStatus: Sendable, Equatable {
    fileprivate let flags: UInt32

    /// A state carries guest memory without a record of the original files.
    public var restored: Bool { flags & UInt32(NP2A_LOADED_RESTORED) != 0 }

    /// Setting keys in the same order as the ROM switches. A font can
    /// combine characters from several files and the built-in glyphs.
    public var loadedSettings: [String] {
        let groups = [("USE_BIOS", NP2A_LOADED_BIOS), ("IDE_BIOS", NP2A_LOADED_IDE),
                      ("SND_ROM", NP2A_LOADED_SOUND), ("SCSI_ROM", NP2A_LOADED_SCSI),
                      ("GPIB_ROM", NP2A_LOADED_GPIB), ("PCI_ROM", NP2A_LOADED_PCI),
                      ("FONT_ROM", NP2A_LOADED_FONT)]
        return groups.compactMap { key, mask in flags & UInt32(mask) == 0 ? nil : key }
    }
}

/// Drive indicator state.
public struct DriveStatus: Sendable, Equatable {
    public var rawValue: UInt32

    /// The floppy drive mask latched at the last reset or state load.
    public func floppyInstalled(_ drive: Int) -> Bool {
        (0..<4).contains(drive) && rawValue & (UInt32(NP2A_DRIVE_FDD0_INSTALLED) << UInt32(drive)) != 0
    }

    public func floppyInserted(_ drive: Int) -> Bool {
        (0..<4).contains(drive) && rawValue & (UInt32(NP2A_DRIVE_FDD0_INSERTED) << UInt32(drive)) != 0
    }

    public func floppyAccess(_ drive: Int) -> Bool {
        (0..<4).contains(drive) && rawValue & (UInt32(NP2A_DRIVE_FDD0_ACCESS) << UInt32(drive)) != 0
    }

    /// A hard disk (SASI/IDE or SCSI, not a CD-ROM drive) was read or
    /// written during the last five frames.
    public var hardDiskAccess: Bool { rawValue & UInt32(NP2A_DRIVE_HDD_ACCESS) != 0 }
    /// The CD-ROM drive was read during the last five frames.
    public var cdAccess: Bool { rawValue & UInt32(NP2A_DRIVE_CD_ACCESS) != 0 }
    /// A MIDI port took a byte during the last five frames, or a MIDI
    /// synthesizer still sounds.
    public var midiActivity: Bool { rawValue & UInt32(NP2A_DRIVE_MIDI_ACTIVITY) != 0 }
}

/// The MIDI output (np2a_midi_status): the boards' ports, their
/// synthesizers and the SoundFont they play.
public struct MIDIStatus: Sendable, Equatable {
    /// What became of the SoundFont setting (sf2_file).
    public enum SoundFontState: Sendable, Equatable {
        /// No SoundFont is chosen.
        case none
        case loaded
        /// The file does not exist.
        case notFound
        /// The file could not be opened (no permission, ...).
        case noAccess
        /// The file is not a SoundFont the synthesizer takes.
        case unusable
    }

    /// A MIDI port of the emulated machine.
    public enum Port: Int, CaseIterable, Sendable {
        case mpu98II = 0
        case smpuA = 1
        case smpuB = 2
    }

    /// Why the SoundFont is unusable or a synthesizer failed (np2a_midi_problem).
    public enum Problem: Sendable, Equatable {
        case none
        case notSoundFont
        /// A version or format the synthesizer does not take (SF3, compressed samples).
        case unsupported
        /// Truncated, damaged, or nothing playable in it.
        case damaged
        /// The file opened but could not be read.
        case readFailed
        case outOfMemory
        /// A synthesizer could not be created or set to its module.
        case synthesizer
        case `internal`
    }

    public var soundFont: SoundFontState
    public var problem: Problem
    /// Ports whose board was enabled at the last reset or state load.
    public var boards: Set<Port>
    /// Ports that are connected: board enabled and a SoundFont chosen.
    public var ports: Set<Port>
    /// Ports with a synthesizer.
    public var synths: Set<Port>
    /// Ports whose stream the core does not mix (its stream table was full).
    public var dropped: Set<Port>
    public var activeVoices: Int
    public var presetCount: Int
    /// MIDI bytes the connected ports took since the core started.
    public var bytes: UInt64
    /// The SoundFont's own title.
    public var name: String
    /// English reason for a problem, for diagnostics.
    public var detail: String

    static func soundFontState(_ raw: np2a_soundfont_state) -> SoundFontState {
        switch raw {
        case NP2A_SOUNDFONT_LOADED: .loaded
        case NP2A_SOUNDFONT_NOT_FOUND: .notFound
        case NP2A_SOUNDFONT_NO_ACCESS: .noAccess
        case NP2A_SOUNDFONT_UNUSABLE: .unusable
        default: .none
        }
    }

    static func problem(_ raw: np2a_midi_problem) -> Problem {
        switch raw {
        case NP2A_MIDI_PROBLEM_NOT_SOUNDFONT: .notSoundFont
        case NP2A_MIDI_PROBLEM_UNSUPPORTED: .unsupported
        case NP2A_MIDI_PROBLEM_DAMAGED: .damaged
        case NP2A_MIDI_PROBLEM_READ_FAILED: .readFailed
        case NP2A_MIDI_PROBLEM_OUT_OF_MEMORY: .outOfMemory
        case NP2A_MIDI_PROBLEM_SYNTHESIZER: .synthesizer
        case NP2A_MIDI_PROBLEM_INTERNAL: .internal
        default: .none
        }
    }

    static func text<T>(_ tuple: T) -> String {
        withUnsafeBytes(of: tuple) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
    }

    init(_ raw: np2a_midi_status) {
        soundFont = Self.soundFontState(raw.soundfont)
        problem = Self.problem(raw.problem)
        func ports(_ bits: UInt32) -> Set<Port> {
            Set(Port.allCases.filter { bits & (1 << UInt32($0.rawValue)) != 0 })
        }
        boards = ports(raw.boards)
        self.ports = ports(raw.ports)
        synths = ports(raw.synths)
        dropped = ports(raw.dropped)
        activeVoices = Int(raw.active_voices)
        presetCount = Int(raw.preset_count)
        bytes = raw.bytes
        name = Self.text(raw.name)
        detail = Self.text(raw.detail)
    }
}

/// What the app shows of the MIDI output, published by EmulatorSession
/// whenever it changes: MIDIStatus without the values that change with
/// every note.
public struct MIDISummary: Sendable, Equatable {
    public var soundFont: MIDIStatus.SoundFontState = .none
    public var problem: MIDIStatus.Problem = .none
    public var boards: Set<MIDIStatus.Port> = []
    public var ports: Set<MIDIStatus.Port> = []
    public var dropped: Set<MIDIStatus.Port> = []
    /// The SoundFont's own title.
    public var name = ""

    public init() {}

    public init(_ status: MIDIStatus) {
        soundFont = status.soundFont
        problem = status.problem
        boards = status.boards
        ports = status.ports
        dropped = status.dropped
        name = status.name
    }
}

/// What a SoundFont file is (np2a_soundfont_info).
public struct SoundFontInfo: Sendable, Equatable {
    /// .loaded: the file is a SoundFont the synthesizer takes.
    public var state: MIDIStatus.SoundFontState
    /// Why the file is unusable, or why it could not be installed.
    public var problem: MIDIStatus.Problem
    public var presetCount: Int
    /// Bytes.
    public var fileSize: UInt64
    /// The SoundFont's own title.
    public var name: String
    /// English reason for a problem, for diagnostics.
    public var detail: String

    init(_ raw: np2a_soundfont_info) {
        state = MIDIStatus.soundFontState(raw.state)
        problem = MIDIStatus.problem(raw.problem)
        presetCount = Int(raw.preset_count)
        fileSize = raw.file_size
        name = MIDIStatus.text(raw.name)
        detail = MIDIStatus.text(raw.detail)
    }
}

/// A SoundFont that could not be installed: the file is not usable, or a
/// synthesizer could not be created. The machine's SoundFont is unchanged.
public struct SoundFontError: Error, Sendable, Equatable {
    public var info: SoundFontInfo
}

/// A SoundFont opened and checked off the emulation thread
/// (EmulatorCore.openSoundFont(at:kind:)), for installSoundFont(_:). Closed
/// when released, unless it was installed: then the core owns it.
public final class SoundFontHandle: Sendable {
    /// The core whose functions opened it, and the only one it installs in.
    public let kind: CoreKind
    /// What the file is.
    public let info: SoundFontInfo
    /// The C handle: an np2a_soundfont touches no core state, and only the
    /// thread that takes it out of the lock uses it.
    private struct Raw: @unchecked Sendable {
        let pointer: OpaquePointer
    }

    private let raw: Mutex<Raw?>

    init(kind: CoreKind, pointer: OpaquePointer, info: SoundFontInfo) {
        self.kind = kind
        self.info = info
        self.raw = Mutex(Raw(pointer: pointer))
    }

    /// Hands the C handle over (to the core, or to close()); nil once it
    /// was handed over.
    func take() -> OpaquePointer? {
        raw.withLock { r in
            let taken = r?.pointer
            r = nil
            return taken
        }
    }

    /// Whether the handle still holds its SoundFont (not installed, not
    /// closed).
    public var isOpen: Bool { raw.withLock { $0 != nil } }

    /// Frees the SoundFont now unless it was installed (any thread).
    public func close() {
        if let p = take() {
            kind.api.pointee.soundfont_close(p)
        }
    }

    deinit {
        close()
    }
}

/// State of a floppy drive.
public struct FloppyDriveState: Sendable, Equatable {
    /// Path of the disk in the drive (also while an insertion is pending).
    public var path: String?
    /// A disk is in the drive and readable.
    public var isReady: Bool
    /// A disk was inserted and becomes ready after the disk-change delay.
    public var isPending: Bool
    /// The disk is write-protected.
    public var isReadOnly: Bool

    public init(path: String? = nil, isReady: Bool = false, isPending: Bool = false, isReadOnly: Bool = false) {
        self.path = path
        self.isReady = isReady
        self.isPending = isPending
        self.isReadOnly = isReadOnly
    }

    public var url: URL? { path.map { URL(fileURLWithPath: $0) } }
    public var isEmpty: Bool { path == nil }
}

/// Pad state for the PC-98 joystick port.
public struct JoystickButtons: OptionSet, Sendable, Hashable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }

    public static let up = JoystickButtons(rawValue: UInt32(NP2A_JOY_UP))
    public static let down = JoystickButtons(rawValue: UInt32(NP2A_JOY_DOWN))
    public static let left = JoystickButtons(rawValue: UInt32(NP2A_JOY_LEFT))
    public static let right = JoystickButtons(rawValue: UInt32(NP2A_JOY_RIGHT))
    /// Trigger A.
    public static let button1 = JoystickButtons(rawValue: UInt32(NP2A_JOY_BUTTON1))
    /// Trigger B.
    public static let button2 = JoystickButtons(rawValue: UInt32(NP2A_JOY_BUTTON2))
    /// Trigger A with the core's rapid fire.
    public static let rapid1 = JoystickButtons(rawValue: UInt32(NP2A_JOY_RAPID1))
    /// Trigger B with the core's rapid fire.
    public static let rapid2 = JoystickButtons(rawValue: UInt32(NP2A_JOY_RAPID2))
}

/// Keys the XSHIFT setting makes latch (np2a_keyboard_locks).
public struct KeyboardLocks: OptionSet, Sendable, Hashable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }

    public static let shift = KeyboardLocks(rawValue: UInt32(NP2A_LOCK_SHIFT))
    public static let ctrl = KeyboardLocks(rawValue: UInt32(NP2A_LOCK_CTRL))
    public static let grph = KeyboardLocks(rawValue: UInt32(NP2A_LOCK_GRPH))
}

/// Blank floppy image formats.
public enum NewFloppyFormat: String, CaseIterable, Sendable, Codable {
    /// D88, 2HD (1.25 MB class), unformatted.
    case d88_2HD
    /// D88, 2DD (640 KB class), unformatted.
    case d88_2DD
    /// Raw 1.25 MB image (77 x 2 x 8 x 1024 bytes), zero-filled.
    case raw2HD
    /// Raw 1.44 MB image, zero-filled.
    case raw144

    var cValue: np2a_floppy_format {
        switch self {
        case .d88_2HD: NP2A_FLOPPY_D88_2HD
        case .d88_2DD: NP2A_FLOPPY_D88_2DD
        case .raw2HD: NP2A_FLOPPY_RAW_2HD_125
        case .raw144: NP2A_FLOPPY_RAW_2HD_144
        }
    }

    /// File name extension of the format.
    public var fileExtension: String {
        switch self {
        case .d88_2HD, .d88_2DD: "d88"
        case .raw2HD: "hdm"
        case .raw144: "img"
        }
    }
}

/// Which machine an EmulatorCore emulates, and so which of the two builds
/// of the core it runs. Both are linked into the binary; one is initialised
/// at a time. The raw value names the machine type in records and options
/// ("pc9821", "pc9801").
public enum CoreKind: String, CaseIterable, Codable, Sendable {
    /// PC-9821 mode: the IA-32 core (NP2Core, upstream's np21kai
    /// configuration). The default.
    case pc9821
    /// PC-9801 mode: the i286 core (NP2Core98, upstream's np2kai
    /// configuration).
    case pc9801

    /// The core's section of np2a.ini (NP2A_INI_SECTION in np2a_ini.c).
    public var settingsSection: String {
        switch self {
        case .pc9821: SettingsFile.section
        case .pc9801: SettingsFile.pc9801Section
        }
    }

    /// Suffix used by per-machine files and preference keys.
    public var fileSuffix: String {
        switch self {
        case .pc9821: ""
        case .pc9801: ".pc9801"
        }
    }

    /// The core's function table (NP2ACoreAPI.h): constant data of the core,
    /// valid for the life of the process.
    var api: UnsafePointer<np2a_core_api> {
        switch self {
        case .pc9821: np2a_core_ia32()
        case .pc9801: np2a_core_i286()
        }
    }

    /// The kind whose function table api is, or nil.
    init?(api: UnsafePointer<np2a_core_api>) {
        guard let kind = Self.allCases.first(where: { $0.api == api }) else { return nil }
        self = kind
    }
}

/// Optional parts of the core that a build can leave out (np2a_has_feature).
public enum CoreFeature: CaseIterable, Sendable {
    /// The optional fmgen engine, available with NP2A_FMGEN=1.
    case fmgen
    /// The Sound Blaster 16 emulation; left out by NP2A_SB16=0.
    case soundBlaster16
    /// MIDI output through NeiroKit's SoundFont synthesizer; left out by
    /// NP2A_MIDI=0.
    case midi
    /// Experimental RS processor, PC-9821 only.
    case rs

    var cValue: np2a_feature {
        switch self {
        case .fmgen: NP2A_FEATURE_FMGEN
        case .soundBlaster16: NP2A_FEATURE_SB16
        case .midi: NP2A_FEATURE_MIDI
        case .rs: NP2A_FEATURE_RS
        }
    }
}

/// Blank hard disk image formats.
public enum NewHardDiskFormat: String, CaseIterable, Sendable, Codable {
    /// T98-Next NHD (SASI/IDE and SCSI).
    case nhd
    /// Anex86 HDI (SASI/IDE and SCSI).
    case hdi
    /// T98 THD (SASI/IDE only), 5...256 MB.
    case thd
    /// Virtual98 HDD (.hdd, SCSI only), 2...512 MB.
    case vhd

    /// These formats let the guest install its own IPL during disk initialisation.
    public var supportsEmptyBootSector: Bool { self == .nhd || self == .hdi }

    func cValue(emptyBootSector: Bool) -> np2a_hdd_format {
        switch self {
        case .nhd: emptyBootSector ? NP2A_HDD_NHD_EMPTY : NP2A_HDD_NHD
        case .hdi: emptyBootSector ? NP2A_HDD_HDI_EMPTY : NP2A_HDD_HDI
        case .thd: NP2A_HDD_THD
        case .vhd: NP2A_HDD_VHD
        }
    }

    public var fileExtension: String { self == .vhd ? "hdd" : rawValue }

    /// Sizes in megabytes the core accepts for the format.
    public var sizeRange: ClosedRange<Int> {
        switch self {
        case .nhd: 1...32_767
        case .hdi: 1...Int(UInt32.max) / (15 * 8 * 17 * 512)
        case .thd: 5...256
        case .vhd: 2...512
        }
    }

    /// The sizes offered when large images are allowed (NP2kai for Windows'
    /// MAKELHDD): NHD images up to 130558 MB, the largest a 28-bit LBA
    /// addresses (NHD_MAXSIZE28), which NP2kai for Windows shows as the
    /// limit. HDI keeps its range: its header holds the size in bytes as 32
    /// bits.
    public func sizeRange(allowingLargeImages large: Bool) -> ClosedRange<Int> {
        large && self == .nhd ? 1...130_558 : sizeRange
    }

    /// The size typed into New Disk Image's field, in megabytes, or nil if
    /// it is no whole number in sizeRange(allowingLargeImages:) (the field,
    /// its stepper and Create go by this).
    public func size(from text: String, allowingLargeImages large: Bool) -> Int? {
        // Full-width digits typed with a Japanese input method count too.
        let halfWidth = text.applyingTransform(.fullwidthToHalfwidth, reverse: false) ?? text
        let digits = halfWidth.trimmingCharacters(in: .whitespaces).replacingOccurrences(of: ",", with: "")
        guard let value = Int(digits), sizeRange(allowingLargeImages: large).contains(value) else { return nil }
        return value
    }
}

/// The emulated PC-98.
///
/// The upstream core keeps its state in globals, so at most one
/// EmulatorCore exists at a time, of either kind: creating a second one
/// while one exists throws `EmulatorError.invalidState`. Use it from one
/// thread (the emulation thread); the static audio and input members may be
/// used from any thread as documented in NP2A.h.
///
/// Which core a call reaches: an instance member, the instance's own core;
/// the static audio and input members, the active core (the one that
/// exists, or none: they then do nothing and return 0); disk image
/// creation, the PC-9821 core (it needs no running core); the metadata
/// statics, the core of their `kind` argument (CoreCatalog reads them once
/// per process).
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
        // Only set by the internal presentation path. Public callers always
        // receive a contiguous BGRX view from withFramebuffer.
        var native: RGB565Planes?
    }

    public let configuration: EmulatorConfiguration
    /// The machine this instance emulates.
    public let kind: CoreKind
    /// The function table of this instance's core.
    let api: UnsafePointer<np2a_core_api>

    /// The one-core lock: true while an EmulatorCore holds an initialised
    /// core. Taken before the core is initialised and released after it is
    /// terminated, so a second initialisation, of either core, is refused.
    private static let coreAlive = Mutex(false)

    /// Starts the machine and resets it.
    public init(configuration: EmulatorConfiguration, kind: CoreKind = .pc9821) throws {
        let api = kind.api
        // Everything that can fail happens before the stored properties are
        // set, so a refused or failed start never runs deinit (which would
        // end the core of the instance that holds the lock).
        try Self.start(api, configuration: configuration)
        self.configuration = configuration
        self.kind = kind
        self.api = api
    }

    /// Takes the one-core lock and initialises the core; on success makes it
    /// the active core (NP2AActiveCoreSet), on failure releases the lock.
    private static func start(_ api: UnsafePointer<np2a_core_api>, configuration: EmulatorConfiguration) throws {
        let acquired = coreAlive.withLock { alive -> Bool in
            guard !alive else { return false }
            alive = true
            return true
        }
        guard acquired else { throw EmulatorError.invalidState }
        var cfg = np2a_config()
        api.pointee.config_init(&cfg)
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
        let romDirectory = configuration.romDirectory ?? configuration.baseDirectory
        let result = configuration.baseDirectory.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return romDirectory.withUnsafeFileSystemRepresentation { romPath -> np2a_result in
                guard let romPath else { return NP2A_ERROR_INVALID_ARGUMENT }
                cfg.base_dir = path
                cfg.rom_dir = romPath
                return api.pointee.initialize_with_soundfont(&cfg, configuration.soundFont)
            }
        }
        guard result == NP2A_OK else {
            coreAlive.withLock { $0 = false }
            throw EmulatorError(result) ?? .failed
        }
        NP2AActiveCoreSet(api)
        if let mode = configuration.rsBackend, api.pointee.has_feature(NP2A_FEATURE_RS) {
            _ = api.pointee.rs_select(mode.cValue)
        }
        if !configuration.initialSettings.isEmpty {
            // Rejected values keep what np2a.ini or the default gave.
            for entry in configuration.initialSettings {
                _ = api.pointee.setting_set(entry.key, entry.value)
            }
            api.pointee.reset()
        }
    }

    /// Version of the C facade of a core.
    public static func apiVersion(kind: CoreKind) -> Int { Int(kind.api.pointee.api_version) }

    /// Whether a core includes an optional feature.
    public static func hasFeature(_ feature: CoreFeature, kind: CoreKind) -> Bool {
        kind.api.pointee.has_feature(feature.cValue)
    }

    /// The audio output stops before the core does (EmulatorSession), and
    /// the active core is cleared before the core terminates; a render
    /// callback that read it just before still calls valid code (the tables
    /// and the audio queue are static data of the core).
    deinit {
        NP2AActiveCoreSet(nil)
        api.pointee.terminate()
        Self.coreAlive.withLock { $0 = false }
    }

    /// Upstream NP2kai version of a core.
    public static func coreVersion(kind: CoreKind) -> String {
        kind.api.pointee.core_version().map { String(cString: $0) } ?? ""
    }

    /// NeiroKit version compiled into the core, or nil without MIDI output.
    public static func neiroKitVersion(kind: CoreKind) -> String? {
        kind.api.pointee.neirokit_version().map { String(cString: $0) }
    }

    /// The kind of the active core (the one that exists), or nil.
    public static var activeKind: CoreKind? { NP2AActiveCoreGet().flatMap { CoreKind(api: $0) } }

    // MARK: Running

    /// Hardware reset. Applies the settings and the ROM-folder files as a
    /// relaunch does, the sample rate (SampleHz) included: audioSampleRate
    /// can change here, and audio queued before the reset is dropped.
    public func reset() {
        api.pointee.reset()
    }

    /// Runs one emulated video frame (about 1/56.4 s).
    public func runFrame() {
        api.pointee.run_frame()
    }

    /// Give the renderer access to RS-GPU scanout even when there are
    /// several completed page flips inside one GDC refresh interval.
    /// The core borrows the store synchronously and never owns it.
    func runFrame(deliveringFlipsTo store: FrameStore) {
        withExtendedLifetime(store) {
            api.pointee.run_frame_with_flips({ context, pixels, width, height, renderID, sceneEnds in
                guard let context, let pixels else { return }
                let store = Unmanaged<FrameStore>.fromOpaque(context).takeUnretainedValue()
                let stride = Int(width) * 4
                store.publish(width: Int(width), height: Int(height), bytesPerRow: stride,
                              pixels: UnsafeRawBufferPointer(start: pixels, count: stride * Int(height)),
                              flip: true, renderID: renderID, sceneEnds: sceneEnds)
            }, Unmanaged.passUnretained(store).toOpaque())
        }
    }

    /// Runs several frames.
    public func run(frames: Int) {
        let runFrame = api.pointee.run_frame
        for _ in 0..<max(frames, 0) {
            runFrame()
        }
    }

    /// Frames run since start.
    public var frameCount: UInt64 { api.pointee.frame_count() }

    /// Emulated time since start in nanoseconds (sum of the frame periods).
    public var emulatedTimeNanoseconds: UInt64 { api.pointee.emulated_time_ns() }

    // MARK: Video

    /// Calls body with the current frame. The pixel buffer is valid only
    /// inside body. Reading clears the dirty and size-changed flags.
    public func withFramebuffer<R>(_ body: (Framebuffer) throws -> R) throws -> R {
        var fb = np2a_framebuffer()
        try EmulatorError.check(api.pointee.get_framebuffer(&fb))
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

    func withPresentationFramebuffer(_ body: (Framebuffer) -> Void) throws {
        var raw = np2a_rgb565()
        if api.pointee.get_rgb565(&raw), let primary = raw.primary {
            let planes = RGB565Planes(primary: primary, odd: raw.odd, pitch: Int(raw.pitch))
            body(Framebuffer(width: Int(raw.width), height: Int(raw.height), bytesPerRow: 0,
                             pixels: UnsafeRawBufferPointer(start: nil, count: 0),
                             isDirty: raw.dirty, sizeChanged: raw.size_changed, native: planes))
        } else {
            try withFramebuffer(body)
        }
    }

    // MARK: Audio

    /// Sample rate of the audio produced by the core.
    public var audioSampleRate: Int { Int(api.pointee.audio_sample_rate()) }

    /// Stereo frames omitted from the playback queue as of the last speed
    /// transition. Read on the core thread after returning to normal speed.
    public private(set) var fastForwardedAudioFrames: UInt64 = 0

    func setAudioFastForward(_ enabled: Bool) {
        fastForwardedAudioFrames = api.pointee.audio_fast_forward(enabled)
    }

    /// Fills buffer (interleaved signed 16-bit stereo, 2 * frames values)
    /// from the active core's audio queue, padding with silence (all of it
    /// when no core exists). Returns the number of frames that came from the
    /// emulator. Safe on a real-time audio thread.
    public static func pullAudio(into buffer: UnsafeMutablePointer<Int16>, frames: Int) -> Int {
        guard frames > 0 else { return 0 }
        guard let api = NP2AActiveCoreGet() else {
            buffer.update(repeating: 0, count: frames * 2)
            return 0
        }
        return api.pointee.audio_pull(buffer, frames)
    }

    /// Stereo frames waiting in the active core's audio queue (0 when no
    /// core exists). Any thread.
    public static var audioAvailable: Int { NP2AActiveCoreGet()?.pointee.audio_available() ?? 0 }

    /// Capacity of the active core's audio queue in stereo frames (0 when
    /// no core exists).
    public static var audioCapacity: Int { NP2AActiveCoreGet()?.pointee.audio_capacity() ?? 0 }

    // MARK: Input (any thread; to the active core, nothing when none exists)

    public static func keyDown(_ code: UInt8) { NP2AActiveCoreGet()?.pointee.key_down(code) }
    public static func keyUp(_ code: UInt8) { NP2AActiveCoreGet()?.pointee.key_up(code) }
    public static func releaseAllKeys() { NP2AActiveCoreGet()?.pointee.key_release_all() }

    /// The SHIFT, CTRL and GRPH keys that XSHIFT makes latch and that are
    /// locked now (as of the last frame); empty when no core exists.
    public static var keyboardLocks: KeyboardLocks {
        KeyboardLocks(rawValue: NP2AActiveCoreGet()?.pointee.keyboard_locks() ?? 0)
    }
    public static func mouseMove(dx: Int32, dy: Int32) { NP2AActiveCoreGet()?.pointee.mouse_move(dx, dy) }
    static func mousePosition(_ point: (x: UInt16, y: UInt16)?) {
        NP2AActiveCoreGet()?.pointee.mouse_position(point != nil, point?.x ?? 0, point?.y ?? 0)
    }
    static var mousePositionUsed: Bool {
        NP2AActiveCoreGet()?.pointee.mouse_position_used() ?? false
    }

    static func mouseWheel(steps: Int32) {
        NP2AActiveCoreGet()?.pointee.mouse_wheel(steps)
    }
    public static func mouseButtons(left: Bool, right: Bool) {
        NP2AActiveCoreGet()?.pointee.mouse_buttons(left, right)
    }
    /// State of the pad on the joystick port. Any thread.
    public static func setJoystick(connected: Bool, buttons: JoystickButtons) {
        NP2AActiveCoreGet()?.pointee.joystick_set(connected, buttons.rawValue)
    }
    static func sampleJoystick(buttons: JoystickButtons, x: UInt16, y: UInt16, face: UInt8) {
        NP2AActiveCoreGet()?.pointee.joystick_sample(true, buttons.rawValue, x, y, face)
    }

    public func keyDown(_ code: UInt8) { api.pointee.key_down(code) }
    public func keyUp(_ code: UInt8) { api.pointee.key_up(code) }
    public func releaseAllKeys() { api.pointee.key_release_all() }

    // MARK: Drives

    /// Inserts a floppy image into drive 0...3.
    public func insertFloppy(drive: Int, url: URL, readOnly: Bool = false) throws {
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return api.pointee.fdd_insert(Int32(drive), path, readOnly)
        }
        try EmulatorError.check(result)
    }

    public func ejectFloppy(drive: Int) throws {
        try EmulatorError.check(api.pointee.fdd_eject(Int32(drive)))
    }

    /// Sets (or clears, with nil) a hard disk image. Takes effect at the next
    /// reset.
    public func setHardDisk(_ slot: DiskSlot, url: URL?) throws {
        guard let cslot = slot.cValue else { throw EmulatorError.invalidArgument }
        guard let url else {
            try EmulatorError.check(api.pointee.hdd_set(cslot, nil))
            return
        }
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return api.pointee.hdd_set(cslot, path)
        }
        try EmulatorError.check(result)
    }

    public var driveStatus: DriveStatus { DriveStatus(rawValue: api.pointee.drive_status()) }

    /// The MIDI output: the SoundFont, the boards' ports and their
    /// synthesizers. Builds without MIDI output report no SoundFont and no
    /// ports.
    public func midiStatus() throws -> MIDIStatus {
        var raw = np2a_midi_status()
        try EmulatorError.check(api.pointee.midi_status_get(&raw))
        return MIDIStatus(raw)
    }

    /// Loads the SoundFont from an open file (copied from its start)
    /// in place of opening the sf2_file path, for a sandboxed
    /// app that opens the file under its security scope. sf2_file must be
    /// set; the descriptor is not closed and may be closed on return. A file
    /// that is no SoundFont is reported by midiStatus(), not thrown.
    public func loadSoundFont(fileDescriptor: Int32) throws {
        try EmulatorError.check(api.pointee.midi_load_soundfont_fd(fileDescriptor))
    }

    /// MIDI panic, as NP2kai for Windows' menu: every MIDI port gets a MIDI
    /// reset (a synthesizer at Automatic releases its notes, one with an
    /// explicit module is reset).
    public func midiPanic() throws {
        try EmulatorError.check(api.pointee.midi_panic())
    }

    /// Opens and checks a SoundFont without touching any machine
    /// (np2a_soundfont_open): on any thread, also while no core runs. The
    /// file is copied into memory. Returns a handle also for a
    /// file that cannot be used; its info says what the file is. Throws
    /// EmulatorError.failed in builds without MIDI output and when memory
    /// runs out.
    public static func openSoundFont(at url: URL, kind: CoreKind) throws -> SoundFontHandle {
        let api = kind.api
        var raw = np2a_soundfont_info()
        let pointer = url.withUnsafeFileSystemRepresentation { path -> OpaquePointer? in
            guard let path else { return nil }
            return api.pointee.soundfont_open(path, &raw)
        }
        guard let pointer else { throw EmulatorError.failed }
        return SoundFontHandle(kind: kind, pointer: pointer, info: SoundFontInfo(raw))
    }

    /// Makes the handle's SoundFont the machine's (sf2_file its path) without
    /// opening the file again; nil removes the SoundFont (sf2_file empty).
    /// What the MIDI ports play goes on with the new SoundFont. On return
    /// the core holds nothing of the previous SoundFont. The handle is
    /// spent whatever happens (it is closed when the install fails). Throws
    /// SoundFontError, with the previous SoundFont playing on, for a file
    /// that cannot be used or a synthesizer that cannot be created; and
    /// EmulatorError.invalidArgument for a handle of another core or one
    /// already spent.
    @discardableResult
    public func installSoundFont(_ handle: SoundFontHandle?) throws -> MIDIStatus {
        var raw = np2a_soundfont_info()
        let result: np2a_result
        if let handle {
            guard handle.kind == kind, let pointer = handle.take() else {
                handle.close()
                throw EmulatorError.invalidArgument
            }
            result = api.pointee.midi_install_soundfont(pointer, &raw)
        } else {
            result = api.pointee.midi_install_soundfont(nil, &raw)
        }
        if result == NP2A_ERROR_FAILED, handle != nil {
            throw SoundFontError(info: SoundFontInfo(raw))
        }
        try EmulatorError.check(result)
        return try midiStatus()
    }

    /// The disk in floppy drive 0...3.
    public func floppyState(drive: Int) -> FloppyDriveState {
        var state = np2a_fdd_state()
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer {
            api.pointee.fdd_get(Int32(drive), $0.baseAddress, $0.count, &state)
        }
        guard result == NP2A_OK else { return FloppyDriveState() }
        let path = Self.string(buffer)
        return FloppyDriveState(
            path: path.isEmpty ? nil : path,
            isReady: state.ready, isPending: state.pending, isReadOnly: state.read_only)
    }

    /// Configured image of a hard disk slot, or nil.
    public func hardDiskPath(_ slot: DiskSlot) -> String? {
        guard let cslot = slot.cValue else { return nil }
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer { api.pointee.hdd_get(cslot, $0.baseAddress, $0.count) }
        let path = Self.string(buffer)
        return (result == NP2A_OK && !path.isEmpty) ? path : nil
    }

    public var romLoadStatus: ROMLoadStatus {
        ROMLoadStatus(flags: api.pointee.loaded_roms())
    }

    /// IDE unit of the CD-ROM drive, or nil when the machine has none.
    public var cdDrive: Int? {
        let drive = api.pointee.cd_drive()
        return drive >= 0 ? Int(drive) : nil
    }

    /// Path of the disc in the CD-ROM drive (including a pending change), or nil.
    public var cdPath: String? {
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer { api.pointee.cd_get($0.baseAddress, $0.count) }
        let path = Self.string(buffer)
        return (result == NP2A_OK && !path.isEmpty) ? path : nil
    }

    /// Inserts a CD-ROM image (or ejects the disc with nil).
    public func setCD(url: URL?) throws {
        guard let url else {
            try EmulatorError.check(api.pointee.cd_insert(nil))
            return
        }
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return api.pointee.cd_insert(path)
        }
        try EmulatorError.check(result)
    }

    // MARK: New disk images (any thread)

    /// The core that creates disk images: always the PC-9821 core's code,
    /// which needs no initialised core (the image code is common to both).
    private static var imageAPI: UnsafePointer<np2a_core_api> { CoreKind.pc9821.api }

    /// The upstream writers open their target with truncation and can
    /// delete it on failure. Give them a fresh file on the same volume.
    /// Only replace a previous save or disk after a successful write.
    static func writeAtomically(to destination: URL, write: (URL) throws -> Void) throws {
        let files = FileManager.default
        guard destination.isFileURL else { throw EmulatorError.invalidArgument }
        let path = destination.path(percentEncoded: false)
        if files.fileExists(atPath: path), !files.isWritableFile(atPath: path) { throw EmulatorError.io }
        guard let directory = try? files.url(for: .itemReplacementDirectory, in: .userDomainMask,
                                             appropriateFor: destination, create: true) else { throw EmulatorError.io }
        defer { try? files.removeItem(at: directory) }
        let temporary = directory.appending(path: "NP2A").appendingPathExtension(destination.pathExtension)
        try write(temporary)
        let status = temporary.withUnsafeFileSystemRepresentation { source in
            destination.withUnsafeFileSystemRepresentation { target -> Int32 in
                guard let source, let target else { return -1 }
                return rename(source, target)
            }
        }
        guard status == 0 else { throw EmulatorError.io }
    }

    /// Creates a blank floppy image.
    public static func createFloppy(at url: URL, format: NewFloppyFormat, label: String = "") throws {
        try writeAtomically(to: url) { temporary in
            let result = temporary.withUnsafeFileSystemRepresentation { path -> np2a_result in
                guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
                return imageAPI.pointee.create_floppy(path, format.cValue, label)
            }
            try EmulatorError.check(result)
        }
    }

    /// Creates a blank hard disk image with the usual boot loader.
    public static func createHardDisk(at url: URL, format: NewHardDiskFormat, sizeMB: Int) throws {
        try createHardDisk(at: url, format: format, sizeMB: sizeMB, emptyBootSector: false)
    }

    /// Use an empty HDI or NHD boot sector for installers that write their own IPL.
    public static func createHardDisk(at url: URL, format: NewHardDiskFormat, sizeMB: Int,
                                      emptyBootSector: Bool) throws {
        guard sizeMB > 0, sizeMB <= Int(UInt32.max),
              !emptyBootSector || format.supportsEmptyBootSector else { throw EmulatorError.invalidArgument }
        let kind = format.cValue(emptyBootSector: emptyBootSector)
        try writeAtomically(to: url) { temporary in
            let result = temporary.withUnsafeFileSystemRepresentation { path -> np2a_result in
                guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
                return imageAPI.pointee.create_hard_disk(path, kind, UInt32(sizeMB))
            }
            try EmulatorError.check(result)
        }
    }

    // MARK: Debugging

    /// Reads guest physical memory as the CPU would (for tests).
    public func readMemory(address: UInt32, count: Int) throws -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: max(count, 0))
        let result = bytes.withUnsafeMutableBytes { api.pointee.debug_read_memory(address, $0.baseAddress, $0.count) }
        try EmulatorError.check(result)
        return bytes
    }

    /// Whether the core has a device connected at a raw disk unit number
    /// (0x00-0x03 IDE, 0x20-0x27 SCSI IDs 0-7), for tests.
    public func debugUnitConnected(_ unit: Int) -> Bool {
        guard let unit = UInt32(exactly: unit) else { return false }
        return api.pointee.debug_unit_connected(unit)
    }

    /// The ports, interrupts and DMA channel the sound boards took at the
    /// last reset, from the core's own state (for tests: BoardResources
    /// must agree with it).
    public struct DebugSoundResources: Equatable, Sendable {
        /// The OPNAs' base offsets: the PC-9801-86's FM port is 0188h + base.
        public var opnaBase: [Int]
        /// The OPNAs' timer IRQs (meaningful while the timer interrupt is on).
        public var opnaIRQ: [Int]
        /// The PC-9801-118's FM port, PCM IRQ and DMA channel (0xff: none).
        public var fmPort118: Int
        public var irq118: Int
        public var dma118: Int
    }

    public func debugSoundResources() throws -> DebugSoundResources {
        var raw = np2a_debug_sound_resources()
        try EmulatorError.check(api.pointee.debug_sound_resources_get(&raw))
        return DebugSoundResources(opnaBase: [Int(raw.opna_base.0), Int(raw.opna_base.1)],
                                   opnaIRQ: [Int(raw.opna_irq.0), Int(raw.opna_irq.1)],
                                   fmPort118: Int(raw.cs4231_fm_port), irq118: Int(raw.cs4231_irq),
                                   dma118: Int(raw.cs4231_dma))
    }

    /// Writes value to an I/O port as the guest's OUT instruction would,
    /// between frames (for tests of what a guest can do).
    public func debugOut8(port: UInt16, value: UInt8) throws {
        try EmulatorError.check(api.pointee.debug_io_out8(port, value))
    }

    /// The exit() calls of the upstream code since the core started: count,
    /// the status and place ("ideio.c:390") of the first since the last
    /// reset they caused, and whether that reset is still to come (for
    /// tests: the core resets the machine instead of ending the process).
    public struct DebugExit: Equatable, Sendable {
        public var count: Int
        public var status: Int
        public var place: String
        public var isPending: Bool
    }

    public func debugExit() throws -> DebugExit {
        var raw = np2a_debug_exit()
        try EmulatorError.check(api.pointee.debug_exit_get(&raw))
        let place = withUnsafeBytes(of: raw.where) { bytes in
            String(decoding: bytes.prefix { $0 != 0 }, as: UTF8.self)
        }
        return DebugExit(count: Int(raw.count), status: Int(raw.status), place: place, isPending: raw.pending)
    }

    /// The MIDI device's state (for tests): per port (MIDIStatus.Port
    /// order) whether its board is enabled, it is connected, it has a
    /// synthesizer, its stream was registered and mixed since the stream
    /// last restarted, and what each of the synthesizer's 16 parts selects.
    public struct DebugMIDI: Equatable, Sendable {
        /// A part's selection (NeiroKit's NeiroSelection).
        public struct Part: Equatable, Sendable {
            public var map: Int
            public var kind: Int
            public var msb: Int
            public var lsb: Int
            public var program: Int
            public var resolution: Int
            public var hasPreset: Bool
            public var reason: Int
            public var bank: Int
            public var preset: Int
        }

        public struct Unit: Equatable, Sendable {
            public var board: Bool
            public var connected: Bool
            public var synth: Bool
            public var registered: Bool
            public var mixed: Bool
            /// The NeiroKit profile last configured.
            public var profile: Int
            public var voices: Int
            public var parts: [Part]
        }

        public var units: [Unit]
        public var smpuMuteB: Bool
        public var smpuPortBReady: Bool
        /// Frames drained since the stream last restarted.
        public var streamFrames: Int
        /// After this many frames a registered port that has not mixed
        /// counts as dropped.
        public var livenessFrames: Int
        /// The synthesizers' host gain.
        public var gain: Float
    }

    /// What the MIDI ports keep for state files (for tests), per port
    /// (MIDIStatus.Port order).
    public struct DebugMIDIState: Equatable, Sendable {
        public enum Restore: Int, Sendable {
            /// No state section was loaded since the last reset.
            case none = 0
            /// Restored, with the SoundFont the state was saved with.
            case sameSoundFont = 1
            /// Restored, with another SoundFont.
            case otherSoundFont = 2
            /// Waiting for the port to get a synthesizer.
            case pending = 3
            /// A section the port does not take.
            case rejected = 4
        }

        public struct Unit: Equatable, Sendable {
            public var restore: Restore
            public var pending: Bool
            /// Running status the port follows (0: none).
            public var runningStatus: Int
            public var inSysEx: Bool
            /// Keys the port counts as sounding.
            public var heldKeys: Int
            /// Bit n: the hold pedal of channel n is down.
            public var sustain: Int
            /// Notes struck again by the last restore.
            public var restruck: Int
            /// Bytes of the port's section in a state saved now (0: none).
            public var sectionBytes: Int
        }

        public var units: [Unit]
        /// Bytes of the loaded SoundFont.
        public var fileSize: UInt64
    }

    public func debugMIDIState() throws -> DebugMIDIState {
        var raw = np2a_debug_midi_state()
        try EmulatorError.check(api.pointee.debug_midi_state_get(&raw))
        let units: [np2a_debug_midi_state_unit] = withUnsafeBytes(of: raw.unit) {
            Array($0.bindMemory(to: np2a_debug_midi_state_unit.self))
        }
        return DebugMIDIState(
            units: units.map {
                DebugMIDIState.Unit(
                    restore: DebugMIDIState.Restore(rawValue: Int($0.restore)) ?? .none, pending: $0.pending != 0,
                    runningStatus: Int($0.running), inSysEx: $0.in_sysex != 0, heldKeys: Int($0.held),
                    sustain: Int($0.sustain), restruck: Int($0.restruck), sectionBytes: Int($0.section_bytes))
            },
            fileSize: raw.file_size)
    }

    public func debugMIDI() throws -> DebugMIDI {
        var raw = np2a_debug_midi()
        try EmulatorError.check(api.pointee.debug_midi_get(&raw))
        let units: [np2a_debug_midi_unit] = withUnsafeBytes(of: raw.unit) { Array($0.bindMemory(to: np2a_debug_midi_unit.self)) }
        return DebugMIDI(
            units: units.map { unit in
                let parts: [np2a_debug_midi_part] = withUnsafeBytes(of: unit.part) {
                    Array($0.bindMemory(to: np2a_debug_midi_part.self))
                }
                return DebugMIDI.Unit(
                    board: unit.board != 0, connected: unit.connected != 0, synth: unit.synth != 0,
                    registered: unit.registered != 0, mixed: unit.mixed != 0, profile: Int(unit.profile),
                    voices: Int(unit.voices),
                    parts: parts.map {
                        DebugMIDI.Part(map: Int($0.map), kind: Int($0.kind), msb: Int($0.msb), lsb: Int($0.lsb),
                                       program: Int($0.program), resolution: Int($0.resolution),
                                       hasPreset: $0.has_preset != 0, reason: Int($0.reason),
                                       bank: Int($0.bank), preset: Int($0.preset))
                    })
            },
            smpuMuteB: raw.smpu_mute_b != 0, smpuPortBReady: raw.smpu_port_b_ready != 0,
            streamFrames: Int(raw.stream_frames), livenessFrames: Int(raw.liveness_frames), gain: raw.gain)
    }

    /// The entries of a directory of the shared folder (hdrvroot) as the
    /// guest's Hostdrv driver sees them, 8.3 names with "\\" after a
    /// directory; dosPath is "" for the folder's root or a DOS path such as
    /// "\\SUB" (for tests: it needs no driver in the guest).
    public func sharedFolderListing(_ dosPath: String = "") throws -> [String] {
        var buffer = [CChar](repeating: 0, count: 64 * 1024)
        let path = Array(dosPath.utf8CString)
        let result = buffer.withUnsafeMutableBufferPointer { out in
            path.withUnsafeBufferPointer { api.pointee.debug_hostdrv_list($0.baseAddress, out.baseAddress, out.count) }
        }
        try EmulatorError.check(result)
        let text = buffer.withUnsafeBufferPointer { String(cString: $0.baseAddress!) }
        return text.split(separator: "\n").map(String.init)
    }

    // MARK: State

    /// An image file the machine uses, as a state saved now records it.
    public struct ImageInUse: Equatable, Sendable {
        /// "fdd0"..."fdd3", "ide0"..."ide3", "scsi0"..."scsi7".
        public var unit: String
        /// "fdd", "hdd" or "cd".
        public var kind: String
        public var path: String
    }

    /// The image files the machine uses (np2a_images_in_use): what a state
    /// saved now refers to, and what loading it opens again.
    public func imagesInUse() throws -> [ImageInUse] {
        var buffer = [CChar](repeating: 0, count: 16 * 4096)
        let result = buffer.withUnsafeMutableBufferPointer { api.pointee.images_in_use($0.baseAddress, $0.count) }
        try EmulatorError.check(result)
        return Self.string(buffer).split(separator: "\n").compactMap { line in
            let fields = line.split(separator: "\t", maxSplits: 2, omittingEmptySubsequences: false)
            guard fields.count == 3 else { return nil }
            return ImageInUse(unit: String(fields[0]), kind: String(fields[1]), path: String(fields[2]))
        }
    }

    /// Closes the hard disk and CD-ROM image files the core has open, so
    /// that what the machine wrote is in the files (they are opened again
    /// when the machine next uses them).
    public func flushImages() throws {
        try EmulatorError.check(api.pointee.images_flush())
    }

    public func saveState(to url: URL) throws {
        try Self.writeAtomically(to: url) { temporary in
            let result = temporary.withUnsafeFileSystemRepresentation { path -> np2a_result in
                guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
                return api.pointee.state_save(path)
            }
            if result == NP2A_ERROR_SHARED_FOLDER_BUSY { throw RSSharedFolderBusy() }
            try EmulatorError.check(result)
            // Check the final record before committing the slot. In
            // particular a short final write must leave the old slot intact.
            guard Self.machineType(ofStateAt: temporary) == kind else { throw EmulatorError.io }
        }
    }

    /// Loads a state saved by saveState(to:). A state of the other machine
    /// type is refused with MachineTypeMismatch before anything is read into
    /// the machine (machineType(ofStateAt:)); a file that check cannot place
    /// goes to the core for validation. A state containing fmgen chip data
    /// needs a build with fmgen. Other builds throw EmulatorError.fmgenRequired
    /// before changing the machine or ejecting disks.
    public func loadState(from url: URL) throws {
        if let found = Self.machineType(ofStateAt: url), found != kind {
            throw MachineTypeMismatch(expected: kind, found: found)
        }
        let result = url.withUnsafeFileSystemRepresentation { path -> np2a_result in
            guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
            return api.pointee.state_load(path)
        }
        try EmulatorError.check(result)
    }

    /// The machine type a state file was saved by, from its sections (NP2kai
    /// statsave format, statsave.c): the PC-9821 core writes CPUID and CPUMSR
    /// (CPUCORE_IA32 in statsave.tbl), the PC-9801 core neither. nil when the
    /// file is not a complete state in that format (missing, damaged, cut
    /// short), so that only positive evidence refuses a state. Reads the
    /// section headers only; needs no core.
    public static func machineType(ofStateAt url: URL) -> CoreKind? {
        guard let handle = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? handle.close() }
        // NP2FHDR: name[16], vername[28], ver (UINT32), as statsave.tbl's
        // np2flagdef.
        guard let header = try? handle.read(upToCount: 48), header.count == 48,
              [UInt8](header.prefix(16)) == Array("Neko Project II".utf8) + [0],
              let end = try? handle.seekToEnd() else { return nil }
        var position: UInt64 = 48
        var names: Set<String> = []
        // NP2FENT: index[10], ver (UINT16), size (UINT32); the data follows,
        // padded to 16 bytes.
        while position + 16 <= end, names.count < 4096 {
            guard (try? handle.seek(toOffset: position)) != nil,
                  let data = try? handle.read(upToCount: 16), data.count == 16 else { return nil }
            let entry = [UInt8](data)
            let name = String(decoding: entry.prefix(10).prefix { $0 != 0 }, as: UTF8.self)
            if name == "TERMINATE" {
                if names.contains("CPUID") { return .pc9821 }
                return names.contains("CPU286") ? .pc9801 : nil
            }
            let size = entry[12..<16].reversed().reduce(UInt64(0)) { $0 << 8 | UInt64($1) }
            names.insert(name)
            position += 16 + ((size + 15) & ~15)
        }
        return nil
    }

    // MARK: Messages

    /// Takes the oldest queued message from the core.
    public func pollMessage() -> EmulatorMessage? {
        var level = NP2A_MESSAGE_INFO
        var title = [CChar](repeating: 0, count: 256)
        var text = [CChar](repeating: 0, count: 1024)
        let have = title.withUnsafeMutableBufferPointer { t in
            text.withUnsafeMutableBufferPointer { x in
                api.pointee.poll_message(&level, t.baseAddress, t.count, x.baseAddress, x.count)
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

    /// Keys of a core's settings, in its np2a.ini section: [NP2A] for the
    /// PC-9821 core, [NP2A.PC9801] for the PC-9801 core.
    public static func settingKeys(kind: CoreKind) -> [String] {
        let api = kind.api.pointee
        return (0..<api.setting_count()).compactMap { index in
            api.setting_key(index).map { String(cString: $0) }
        }
    }

    /// Value of a setting as INI text, or nil for an unknown key.
    public func setting(_ key: String) -> String? {
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer { api.pointee.setting_get(key, $0.baseAddress, $0.count) }
        return result == NP2A_OK ? Self.string(buffer) : nil
    }

    /// Sets a setting from INI text. Values out of the setting's range or
    /// choices are rejected (`EmulatorError.invalidArgument`, old value
    /// kept). `SettingInfo.apply` says when a change takes effect.
    public func setSetting(_ key: String, to value: String) throws {
        try EmulatorError.check(api.pointee.setting_set(key, value))
    }

    /// Writes np2a.ini now.
    public func saveSettings() throws {
        try EmulatorError.check(api.pointee.settings_save())
    }

    /// Whether the core writes np2a.ini when it stops (initially
    /// EmulatorConfiguration.saveSettings).
    public func setSavesSettingsOnStop(_ save: Bool) {
        api.pointee.set_save_on_terminate(save)
    }

    /// What a setting of a core holds and when a change takes effect, or
    /// nil for an unknown key. Works before a core exists.
    public static func settingInfo(_ key: String, kind: CoreKind) -> SettingInfo? {
        let api = kind.api.pointee
        var info = np2a_setting_info()
        guard api.setting_info_get(key, &info) == NP2A_OK else { return nil }
        var choices = [UInt64](repeating: 0, count: 16)
        let count = choices.withUnsafeMutableBufferPointer {
            api.setting_choices(key, $0.baseAddress, $0.count)
        }
        if count > choices.count {
            choices = [UInt64](repeating: 0, count: count)
            _ = choices.withUnsafeMutableBufferPointer {
                api.setting_choices(key, $0.baseAddress, $0.count)
            }
        }
        return SettingInfo(info, choices: Array(choices.prefix(count)))
    }

    /// The default value of a setting of a core as INI text (the value on a
    /// core started without np2a.ini), or nil for an unknown key. Works
    /// before a core exists.
    public static func settingDefault(_ key: String, kind: CoreKind) -> String? {
        let api = kind.api.pointee
        var buffer = [CChar](repeating: 0, count: 4096)
        let result = buffer.withUnsafeMutableBufferPointer { api.setting_default(key, $0.baseAddress, $0.count) }
        return result == NP2A_OK ? Self.string(buffer) : nil
    }

    /// Names of a core's CPU type presets (NP2kai for Windows' Configure
    /// dialog), in order; not localised.
    public static func cpuPresets(kind: CoreKind) -> [String] {
        let api = kind.api.pointee
        return (0..<api.cpu_preset_count()).compactMap { index in
            api.cpu_preset_name(index).map { String(cString: $0) }
        }
    }

    /// Index into `cpuPresets(kind:)` of the preset the CPUID settings
    /// match, or nil (custom).
    public var currentCPUPreset: Int? {
        let index = api.pointee.cpu_preset_current()
        return index >= 0 ? Int(index) : nil
    }

    /// The CPUID settings a preset of a core sets, in the core's formats
    /// (keys of SettingsPane.cpuPresetKeys; Neko Processor II leaves
    /// cpu_fxcx out, as applying it leaves that value alone), or nil for no
    /// preset. Works before a core exists.
    public static func cpuPresetSettings(_ index: Int, kind: CoreKind) -> [String: String]? {
        guard index >= 0 else { return nil }
        var cpuid = np2a_cpuid()
        guard kind.api.pointee.cpu_preset_cpuid(index, &cpuid) == NP2A_OK else { return nil }
        let numbers: [String: UInt32] = [
            "cpu_fami": cpuid.family, "cpu_mode": cpuid.model, "cpu_step": cpuid.stepping,
            "cpu_feat": cpuid.feature, "cpu_fecx": cpuid.feature_ecx, "cpu_f_ex": cpuid.feature_ex,
            "cpu_fxcx": cpuid.feature_ex_ecx, "cpu_eflg": cpuid.eflags_mask, "cpu_brid": cpuid.brandid,
        ]
        var values: [String: String] = [:]
        for (key, number) in numbers {
            values[key] = SettingValue.format(number: Int(number), for: key)
        }
        if cpuid.keeps_feature_ex_ecx {
            values["cpu_fxcx"] = nil
        }
        return values
    }

    /// Index into `cpuPresets(kind:)` of the preset of a core that the
    /// CPUID settings in values match (the rules of currentCPUPreset), or
    /// nil (custom). Missing or malformed values count as 0. Works before a
    /// core exists.
    public static func cpuPreset(matching values: [String: String], kind: CoreKind) -> Int? {
        func number(_ key: String) -> UInt32 {
            values[key].flatMap { SettingValue.number($0, for: key) }.map { UInt32(truncatingIfNeeded: $0) } ?? 0
        }
        var cpuid = np2a_cpuid()
        cpuid.family = number("cpu_fami")
        cpuid.model = number("cpu_mode")
        cpuid.stepping = number("cpu_step")
        cpuid.feature = number("cpu_feat")
        cpuid.feature_ecx = number("cpu_fecx")
        cpuid.feature_ex = number("cpu_f_ex")
        cpuid.feature_ex_ecx = number("cpu_fxcx")
        cpuid.eflags_mask = number("cpu_eflg")
        cpuid.brandid = number("cpu_brid")
        let index = kind.api.pointee.cpu_preset_match(&cpuid)
        return index >= 0 ? Int(index) : nil
    }

    /// Sets the CPUID settings to a preset (takes effect at the next reset).
    public func applyCPUPreset(_ index: Int) throws {
        guard index >= 0 else { throw EmulatorError.invalidArgument }
        try EmulatorError.check(api.pointee.cpu_preset_apply(index))
    }

    /// The virtual calendar: the guest's clock while the `calendar` setting
    /// is false.
    public func calendar() throws -> EmulatorDateTime {
        var value = np2a_datetime()
        try EmulatorError.check(api.pointee.calendar_get(&value))
        return EmulatorDateTime(value)
    }

    /// Sets the virtual calendar. While the `calendar` setting is false the
    /// offset from the host's clock is kept in `CAL_VOFS`.
    public func setCalendar(_ dateTime: EmulatorDateTime) throws {
        var value = dateTime.cValue
        try EmulatorError.check(api.pointee.calendar_set(&value))
    }

    static func string(_ chars: [CChar]) -> String {
        let bytes = chars.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
        return String(decoding: bytes, as: UTF8.self)
    }
}
