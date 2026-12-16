//
// EmulatorLibrary.swift: where NP2A keeps its files.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// The files of NP2A under one base directory (Application Support/NP2A,
/// inside the app's sandbox container):
///
/// - np2a.ini: machine settings, written by the core;
/// - ROMs/: user-supplied ROM and font files (bios.rom, font.rom, ...), never
///   bundled; the core also writes font.tmp here;
/// - States/: state-save slots.
public struct EmulatorLibrary: Sendable, Equatable {
    public let baseDirectory: URL

    public init(baseDirectory: URL) {
        self.baseDirectory = baseDirectory
    }

    /// The default location in Application Support.
    public static func standard() -> EmulatorLibrary {
        EmulatorLibrary(baseDirectory: URL.applicationSupportDirectory.appending(path: "NP2A", directoryHint: .isDirectory))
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

    /// The configuration for starting the core with this library.
    public func configuration() -> EmulatorConfiguration {
        var configuration = EmulatorConfiguration(baseDirectory: baseDirectory)
        configuration.romDirectory = romsDirectory
        configuration.loadSettings = true
        configuration.saveSettings = true
        return configuration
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
        public var id: String { name }
    }

    /// Known ROM files and whether they are in ROMs/.
    public func romStatus() -> [ROMFile] {
        let fm = FileManager.default
        return Self.knownROMs.map { name, role in
            ROMFile(name: name, role: role, isPresent: fm.fileExists(atPath: romsDirectory.appending(path: name).path))
        }
    }

    static let knownROMs: [(String, ROMFile.Role)] = [
        ("bios.rom", .recommended),
        ("font.rom", .recommended),
        ("sound.rom", .optional),
        ("ide.rom", .optional),
        ("2608_bd.wav", .optional),
        ("2608_sd.wav", .optional),
        ("2608_top.wav", .optional),
        ("2608_hh.wav", .optional),
        ("2608_tom.wav", .optional),
        ("2608_rim.wav", .optional),
    ]

    static let romsReadme = """
    Put the ROM and font files of your own PC-98 here:

      bios.rom      BIOS (without it, NP2A uses its built-in BIOS emulation)
      font.rom      character font (without it, fonts are built from macOS fonts)
      sound.rom     sound board BIOS (optional)
      2608_*.wav    YM2608 rhythm samples (optional)

    NP2A does not include or download any of these files.
    Restart NP2A (or reset the machine) after adding files.

    """

    // MARK: States

    /// Number of state slots.
    public static let stateSlotCount = 10

    public func stateURL(slot: Int) -> URL {
        statesDirectory.appending(path: "slot\(slot).np2s")
    }

    /// The state kept from one launch to the next (General > Resume).
    public var resumeFile: ResumeFile {
        ResumeFile(url: statesDirectory.appending(path: "resume.np2s"))
    }

    /// Modification date of a slot's state, nil when empty.
    public func stateDate(slot: Int) -> Date? {
        let values = try? stateURL(slot: slot).resourceValues(forKeys: [.contentModificationDateKey])
        return values?.contentModificationDate
    }
}
