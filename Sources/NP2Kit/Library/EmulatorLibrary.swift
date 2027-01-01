//
// EmulatorLibrary.swift: where NP2A keeps its files.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// The files of NP2A under one base directory (Application Support/NP2A-RS,
/// inside the app's sandbox container):
///
/// - np2a.ini: machine settings, written by the core: section [NP2A] for
///   the PC-9821 machine, [NP2A.PC9801] for the PC-9801 one;
/// - ROMs/: user-supplied ROM and font files (bios.rom, font.rom, ...), never
///   bundled, shared by both machine types with per-machine switches;
/// - States/: state-save slots and the resume state, per machine type.
///
/// PC-9801 states add ".pc9801" before the extension (CoreKind.fileSuffix).
public struct EmulatorLibrary: Sendable, Equatable {
    public let baseDirectory: URL

    public init(baseDirectory: URL) {
        self.baseDirectory = baseDirectory
    }

    /// The default location in Application Support.
    public static func standard() -> EmulatorLibrary {
        EmulatorLibrary(baseDirectory: URL.applicationSupportDirectory.appending(path: "NP2A-RS", directoryHint: .isDirectory))
    }

    public var romsDirectory: URL { baseDirectory.appending(path: "ROMs", directoryHint: .isDirectory) }
    public var statesDirectory: URL { baseDirectory.appending(path: "States", directoryHint: .isDirectory) }
    public var settingsFile: URL { baseDirectory.appending(path: "np2a.ini") }

    /// Creates the directories (and a short read-me in ROMs/).
    public func prepare() throws {
        let fm = FileManager.default
        try fm.createDirectory(at: baseDirectory, withIntermediateDirectories: true)
        try fm.createDirectory(at: romsDirectory, withIntermediateDirectories: true)
        try fm.createDirectory(at: statesDirectory, withIntermediateDirectories: true)
        let readme = romsDirectory.appending(path: "README.txt")
        if !fm.fileExists(atPath: readme.path) {
            try Self.romsReadme.write(to: readme, atomically: true, encoding: .utf8)
        }
    }

    /// The configuration for starting a machine type's core with this
    /// library. On the first use of the PC-9801 machine it carries the
    /// settings that use copies from the PC-9821 machine
    /// (firstUseSettings(for:)).
    /// Only the Mac app opts into the RS first-run profile. A saved
    /// configuration (including an explicit single CPU) always wins.
    public func configuration(for kind: CoreKind, rsBackend: RSBackend? = nil) -> EmulatorConfiguration {
        var configuration = EmulatorConfiguration(baseDirectory: baseDirectory)
        configuration.romDirectory = romsDirectory
        configuration.loadSettings = true
        configuration.saveSettings = true
        configuration.initialSettings = firstUseSettings(for: kind)
        if let rsBackend, kind == .pc9821, EmulatorCore.hasFeature(.rs, kind: kind) {
            configuration.rsBackend = rsBackend
            if isNewPC9821, let profile = RSWindows2000.defaults {
                configuration.initialSettings = profile.changes(from: CoreCatalog(kind).defaults).map {
                    SettingsFile.Entry($0.key, $0.value)
                }
            }
        }
        return configuration
    }

    private var isNewPC9821: Bool {
        do {
            let data = try Data(contentsOf: settingsFile)
            return !Self.iniLines(String(decoding: data, as: UTF8.self)).contains { line in
                if case .section(let name) = line {
                    return Self.sameName(name, CoreKind.pc9821.settingsSection)
                }
                return false
            }
        } catch let error as CocoaError where error.code == .fileReadNoSuchFile {
            return true
        } catch {
            return false
        }
    }

    // MARK: First use of the PC-9801 machine type

    /// [D5] The settings the first use of the PC-9801 machine type copies
    /// from the PC-9821 machine's section of np2a.ini ([NP2A]), so that the
    /// font file and MIDI output work at once: the font file, its switch, the MIDI
    /// modules, the MIDI volume, and the enables of the MIDI boards
    /// (MPU-PC98II, S-MPU). Everything else starts at the PC-9801 core's
    /// defaults. Never the shared folder (use_hdrv, hdrvroot, hdrv_acc: a
    /// new machine must not get access to a host folder the person did not
    /// choose for it; SettingsFile.sharedFolderKeys) nor its bookmark. This
    /// is user decision 5 of the design (§15); to seed nothing, make the
    /// list empty. The app copies the bookmark of the font file with it
    /// (BookmarkStore.copyFile(name:from:)). Not the SoundFont (sf2_file):
    /// the app keeps one for both machine types (SoundFontStore) and hands
    /// it to whichever core starts (EmulatorConfiguration.soundFont).
    public static let firstUseKeys = [
        "fontfile", "FONT_ROM", "mpu98mod", "smpuAmod", "smpuBmod", "volume_V", "USEMPU98", "USE_SMPU",
    ]

    /// The settings the first use of a machine type takes from the PC-9821
    /// machine (firstUseKeys), as np2a.ini's [NP2A] holds them: for the
    /// PC-9801 machine while np2a.ini has no [NP2A.PC9801] section; empty
    /// otherwise, for the PC-9821 machine, and when [NP2A] has none of them.
    /// Keys the PC-9801 core lacks in this build (the MIDI ones with
    /// NP2A_MIDI=0) are left out.
    public func firstUseSettings(for kind: CoreKind) -> [SettingsFile.Entry] {
        guard kind == .pc9801, let data = try? Data(contentsOf: settingsFile) else { return [] }
        let target = CoreCatalog(kind)
        var values: [String: String] = [:]
        var inSection = false
        for line in Self.iniLines(String(decoding: data, as: UTF8.self)) {
            switch line {
            case .section(let name):
                // Even an empty section means this machine has its own settings.
                if Self.sameName(name, kind.settingsSection) { return [] }
                inSection = Self.sameName(name, CoreKind.pc9821.settingsSection)
            case .entry(let key, let value) where inSection:
                // The last line of a key counts, as for the core.
                if let canonical = target.canonicalKey(key) { values[canonical] = value }
            default:
                break
            }
        }
        return Self.firstUseKeys.compactMap { key in
            guard target.has(key), CoreCatalog(.pc9821).has(key), let value = values[key] else { return nil }
            return SettingsFile.Entry(key, value)
        }
    }

    private enum IniLine {
        case section(String)
        case entry(String, String)
        case other
    }

    /// The lines of np2a.ini as the core's reader classifies them
    /// (parse_line in np2a_ini.c): trimmed of spaces, tabs and line ends;
    /// "[name]" a section, "key=value" an entry, comments and anything else
    /// skipped.
    private static func iniLines(_ text: String) -> [IniLine] {
        // ("\r\n" is one Character in Swift.)
        let blank: Set<Character> = [" ", "\t", "\r", "\n", "\r\n"]
        func trim(_ s: Substring) -> Substring {
            var s = s
            while let first = s.first, blank.contains(first) { s.removeFirst() }
            while let last = s.last, blank.contains(last) { s.removeLast() }
            return s
        }
        return text.split(omittingEmptySubsequences: false, whereSeparator: { $0 == "\n" || $0 == "\r\n" }).map { raw in
            let line = trim(raw[...])
            guard let first = line.first, first != ";", first != "#" else { return .other }
            if first == "[" {
                guard let close = line.firstIndex(of: "]") else { return .other }
                return .section(String(trim(line[line.index(after: line.startIndex)..<close])))
            }
            guard let equals = line.firstIndex(of: "=") else { return .other }
            return .entry(String(trim(line[..<equals])), String(trim(line[line.index(after: equals)...])))
        }
    }

    /// Names compared as strcasecmp compares them (ASCII letters in any case).
    private static func sameName(_ a: String, _ b: String) -> Bool {
        a.utf8.count == b.utf8.count && zip(a.utf8, b.utf8).allSatisfy { x, y in
            func lower(_ c: UInt8) -> UInt8 { (65...90).contains(c) ? c + 32 : c }
            return lower(x) == lower(y)
        }
    }

    // MARK: ROMs

    /// A ROM or data file the core can use.
    public struct ROMFile: Sendable, Hashable, Identifiable {
        public enum Role: String, Sendable {
            /// The machine works without it but is more compatible with it.
            case recommended
            /// Optional extras.
            case optional
        }

        public var name: String
        public var role: Role
        public var isPresent: Bool
        /// Key selecting this family of images. Rhythm samples are independent.
        public var setting: String?
        public var id: String { name }
        /// File metadata only. Passing the length check does not validate the image.
        public var byteCount: Int?
        /// Several files differ only in case and none has the loader's exact name.
        public var hasNameConflict = false
        public var minimumByteCount: Int? {
            switch setting {
            case "USE_BIOS": 0x18000
            case "IDE_BIOS", "GPIB_ROM": 0x2000
            case "SND_ROM": 0x4000
            case "PCI_ROM": 0x8000
            case "SCSI_ROM": 1 // Variable length, including a single bank.
            case "FONT_ROM":
                switch name {
                case "font.rom": 0x46800
                case "font.bmp": 2048 * 256 // Pixel data alone. The header determines its offset.
                case "PC88.FNT": 0x1800
                case "KANJI1.ROM", "KANJI2.ROM": 0x20000
                default: nil
                }
            default: nil
            }
        }
        public var isTooSmall: Bool {
            guard isPresent, let byteCount, let minimumByteCount else { return false }
            return byteCount < minimumByteCount
        }
    }

    /// Presence in the shared directory is independent of the current
    /// machine's switches, card selection and the validity of the image.
    public func romStatus() -> [ROMFile] {
        let fm = FileManager.default
        let entries = (try? fm.contentsOfDirectory(atPath: romsDirectory.path(percentEncoded: false))) ?? []
        return Self.knownROMs.flatMap { setting, names in
            names.map { name in
                var result = ROMFile(name: name, role: setting == "FONT_ROM" ? .recommended : .optional,
                                     isPresent: false, setting: setting)
                // Try both spellings in the same order as the PC-98 loaders.
                // A short uppercase font can be followed by a complete lowercase one.
                let twoSpellings = name == "font.bmp" || name == "font.rom"
                var spellings = twoSpellings ? [name.uppercased(), name] : [name]
                // Match open_rom() in np2a_dosio.c. Rhythm samples use their original paths.
                if setting != nil && !spellings.contains(where: entries.contains) {
                    let matches = entries.filter { Self.sameName($0, name) }
                    if matches.count > 1 {
                        result.hasNameConflict = true
                        return result
                    }
                    if let spelling = matches.first { spellings = [spelling] }
                }
                for spelling in spellings {
                    let url = romsDirectory.appending(path: spelling).resolvingSymlinksInPath()
                    guard let values = try? url.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey]),
                          values.isRegularFile == true else { continue }
                    result.isPresent = true
                    result.byteCount = values.fileSize
                    if !result.isTooSmall { break }
                }
                return result
            }
        }
    }

    static let knownROMs: [(setting: String?, names: [String])] = [
        ("USE_BIOS", ["bios.rom"]),
        ("FONT_ROM", ["font.bmp", "font.rom", "PC88.FNT", "KANJI1.ROM", "KANJI2.ROM"]),
        ("SND_ROM", ["sound14.rom", "sound26.rom", "sound86.rom", "sound118.rom",
                     "soundSPB.rom", "soundMO.rom", "sound.rom"]),
        ("IDE_BIOS", ["ide.rom", "d8000.rom", "bank3.bin", "bios9821.rom"]),
        ("SCSI_ROM", ["scsi.rom"]),
        ("GPIB_ROM", ["gpib.rom"]),
        ("PCI_ROM", ["pci.rom", "bank0.bin"]),
        (nil, ["2608_bd.wav", "2608_sd.wav", "2608_top.wav", "2608_hh.wav", "2608_tom.wav", "2608_rim.wav"]),
    ]

    static let romsReadme = """
    Put files from your own PC-98 here. This folder is shared.
    Select external images per machine in Settings > General, then reset.

      bios.rom      system BIOS for N88-BASIC and some software (off by default)
      ide.rom       model-specific IDE BIOS (PC-9821, off by default, needs USE_BIOS)
      font.rom      character font (built-in NP2A Dot 16 if missing)
      sound.rom     sound board BIOS (the board-specific file takes priority)
      scsi.rom      SCSI BIOS
      gpib.rom      GP-IB BIOS (also requires the board's memory switch)
      pci.rom       PCI BIOS (PC-9821 with PCI, 32 KiB dump, also bank0.bin)
      2608_*.wav    YM2608 rhythm samples

    NP2A does not include or download these files. ITF.ROM is not used.
    The built-in font does not need font.tmp.

    """

    // MARK: States

    /// Number of state slots of each machine type.
    public static let stateSlotCount = 10

    /// A machine type's state slot: States/slotN.np2s for the PC-9821
    /// machine, States/slotN.pc9801.np2s for the PC-9801 one.
    public func stateURL(slot: Int, kind: CoreKind) -> URL {
        statesDirectory.appending(path: "slot\(slot)\(kind.fileSuffix).np2s")
    }

    /// The state of a machine type kept from one launch to the next (General
    /// > Resume): States/resume.np2s with its record resume.json for the
    /// PC-9821 machine, resume.pc9801.np2s and resume.pc9801.json for the
    /// PC-9801 one.
    public func resumeFile(kind: CoreKind) -> ResumeFile {
        ResumeFile(url: statesDirectory.appending(path: "resume\(kind.fileSuffix).np2s"), kind: kind)
    }

    /// Modification date of a machine type's slot, nil when empty.
    public func stateDate(slot: Int, kind: CoreKind) -> Date? {
        let values = try? stateURL(slot: slot, kind: kind).resourceValues(forKeys: [.contentModificationDateKey])
        return values?.contentModificationDate
    }
}
