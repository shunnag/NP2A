//
// SettingsFile.swift: machine settings to and from a file (File > Export
// Settings… and Import Settings…).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// Settings files in np2a.ini's form. Export writes one machine type's
/// settings as np2a.ini holds them, under its section ([NP2A] for the
/// PC-9821 machine, [NP2A.PC9801] for the PC-9801 one). Import reads such a
/// file, or an ini file of NP2kai for Windows (np2kai.ini, a VM
/// configuration: its [NekoProject21] section for the PC-9821 build,
/// [NekoProjectII] for the PC-9801 one), and sets every key the machine
/// type's core has through the core, which checks each value
/// (np2a_setting_set): a value it does not take is reported, not applied.
///
/// A file never mixes machine types: an import reads only the sections of
/// the machine type it goes to ([NP2A] and [NekoProject21] for the PC-9821
/// machine, [NP2A.PC9801] and [NekoProjectII] for the PC-9801 one), as
/// their defaults and ranges differ (ExMemory, SYSIOMSK) and a backup of
/// np2a.ini holds both (machineTypes(in:)).
///
/// Not every key is taken as it is. Paths (the font file, hard disk images)
/// name files on the computer that wrote the file and are imported only when
/// the person agrees (Plan.paths). The shared folder's settings are never
/// imported: a file must not be able to share a folder, let alone let the
/// guest write and delete in it (Plan.sharedFolder). Hidden settings
/// (biospath, which the ROM folder replaces, and keys nothing in the core
/// reads) are neither exported nor imported. The
/// Windows keys NP2A keeps as preferences of its own (the joypad buttons, the
/// D-pad, resume) are imported into them (Plan.preferences).
public enum SettingsFile {
    /// The sections NP2A writes, one per machine type (CoreKind
    /// .settingsSection), and the ones NP2kai for Windows writes (np21.exe,
    /// the PC-9821 build, and np2.exe, the PC-9801 one: ini.cpp).
    public static let section = "NP2A"
    public static let pc9801Section = "NP2A.PC9801"
    public static let windowsSection = "NekoProject21"
    public static let windowsPC9801Section = "NekoProjectII"

    /// The sections of a machine type, NP2A's own first: where several have
    /// a key, the first wins.
    public static func sections(for kind: CoreKind) -> [String] {
        switch kind {
        case .pc9821: [section, windowsSection]
        case .pc9801: [pc9801Section, windowsPC9801Section]
        }
    }

    /// The keys of the shared folder (Hostdrv).
    public static let sharedFolderKeys: Set<String> = ["use_hdrv", "hdrvroot", "hdrv_acc", "usehdrvn"]

    /// Keys of NP2kai for Windows that NP2A keeps as preferences.
    public static let preferenceKeys = ["Joy1_btn", "Joy1POVC", "e_resume"]

    /// A preference an import sets.
    public enum Preference: Sendable, Equatable {
        /// Joy1_btn: the button mapping, in the same byte format.
        case gamepadButtons(GamepadButtonMapping)
        /// Joy1POVC: the D-pad moves the joystick.
        case gamepadDPad(Bool)
        /// e_resume: resume the machine where it stopped.
        case resume(Bool)
    }

    /// The preference an entry of preferenceKeys sets, or nil when its value
    /// is not one Windows writes.
    public static func preference(_ entry: Entry) -> Preference? {
        switch entry.key {
        case "Joy1_btn": GamepadButtonMapping(rawValue: entry.value).map { .gamepadButtons($0) }
        case "Joy1POVC": bool(entry.value).map { .gamepadDPad($0) }
        case "e_resume": bool(entry.value).map { .resume($0) }
        default: nil
        }
    }

    /// A Windows ini boolean (it writes true and false).
    private static func bool(_ value: String) -> Bool? {
        switch value.lowercased() {
        case "true", "1": true
        case "false", "0": false
        default: nil
        }
    }

    public struct Entry: Sendable, Hashable {
        public var key: String
        public var value: String

        public init(_ key: String, _ value: String) {
            self.key = key
            self.value = value
        }
    }

    // MARK: Export

    /// The settings an export of a machine type writes: every one its section
    /// of np2a.ini holds but the hidden ones (biospath, and keys nothing in
    /// the core reads), which an import does not take.
    public static func exportedKeys(for kind: CoreKind) -> [String] {
        CoreCatalog(kind).exportedKeys
    }

    /// The text of an exported file: one key=value line a setting, in the
    /// order given, under the machine type's section, as np2a.ini has them.
    public static func export(_ entries: [Entry], for kind: CoreKind) -> String {
        var text = "[\(kind.settingsSection)]\n"
        for entry in entries {
            text += "\(entry.key)=\(entry.value)\n"
        }
        return text
    }

    // MARK: Import

    /// The text of a file, as NP2kai's profile reader (common/profile.c)
    /// takes it: UTF-16 or UTF-8 after a byte order mark (NP2kai for Windows,
    /// a Unicode build, writes UTF-16LE with one), else UTF-8 (np2a.ini),
    /// else Shift_JIS (the ANSI build of NP2kai for Windows).
    public static func decode(_ data: Data) -> String? {
        let start = [UInt8](data.prefix(3))
        if start.starts(with: [0xff, 0xfe]) {
            return String(data: data.dropFirst(2), encoding: .utf16LittleEndian)
        }
        if start.starts(with: [0xfe, 0xff]) {
            return String(data: data.dropFirst(2), encoding: .utf16BigEndian)
        }
        if start.starts(with: [0xef, 0xbb, 0xbf]) {
            return String(data: data.dropFirst(3), encoding: .utf8)
        }
        if let text = String(data: data, encoding: .utf8) {
            return text
        }
        return String(data: data, encoding: .shiftJIS)
    }

    /// The entries of a machine type's sections (sections(for:)): those of
    /// NP2kai for Windows', then NP2A's own, so that NP2A's wins where both
    /// have a key (and the last line where a section repeats one); nil when
    /// neither holds an entry. The sections of the other machine type are
    /// never read. Lines are parsed as the core's ini reader does:
    /// "key=value", spaces around both trimmed, comments (; or #) and other
    /// sections skipped; keys are spelt as the machine type's core spells
    /// them, matched in any case.
    public static func entries(in text: String, for kind: CoreKind) -> [Entry]? {
        let sections = parse(text)
        let names = Self.sections(for: kind)
        guard names.contains(where: { sections[$0] != nil }) else { return nil }
        let catalog = CoreCatalog(kind)
        let preferences = Dictionary(preferenceKeys.map { ($0.lowercased(), $0) }, uniquingKeysWith: { a, _ in a })
        var merged: [Entry] = []
        var index: [String: Int] = [:]
        for name in names.reversed() {
            for entry in sections[name] ?? [] {
                let canonical = catalog.canonicalKey(entry.key) ?? CoreCatalog.universalKey(entry.key)
                    ?? preferences[entry.key.lowercased()] ?? entry.key
                let normalized = Entry(canonical, entry.value)
                if let at = index[canonical] {
                    merged[at] = normalized
                } else {
                    index[canonical] = merged.count
                    merged.append(normalized)
                }
            }
        }
        return merged
    }

    /// The machine types a file holds settings of: those whose sections
    /// (sections(for:)) hold an entry.
    public static func machineTypes(in text: String) -> Set<CoreKind> {
        let sections = parse(text)
        return Set(CoreKind.allCases.filter { kind in self.sections(for: kind).contains { sections[$0] != nil } })
    }

    /// The entries of every section NP2A reads, by section name (as
    /// sections(for:) spells it); sections without an entry are absent.
    private static func parse(_ text: String) -> [String: [Entry]] {
        let known = CoreKind.allCases.flatMap { sections(for: $0) }
        var sections: [String: [Entry]] = [:]
        var current: String?
        for rawLine in text.split(omittingEmptySubsequences: false, whereSeparator: \.isNewline) {
            // (A byte order mark left in the text is not part of the line.)
            let line = rawLine.trimmingCharacters(in: .whitespaces.union(CharacterSet(charactersIn: "\u{FEFF}")))
            if line.isEmpty || line.hasPrefix(";") || line.hasPrefix("#") { continue }
            if line.hasPrefix("[") {
                if let end = line.firstIndex(of: "]") {
                    let name = line[line.index(after: line.startIndex)..<end].trimmingCharacters(in: .whitespaces)
                    current = known.first { $0.caseInsensitiveCompare(name) == .orderedSame }
                } else {
                    current = nil
                }
                continue
            }
            guard let current, let equals = line.firstIndex(of: "=") else { continue }
            let key = line[..<equals].trimmingCharacters(in: .whitespaces)
            let value = line[line.index(after: equals)...].trimmingCharacters(in: .whitespaces)
            guard !key.isEmpty else { continue }
            sections[current, default: []].append(Entry(key, value))
        }
        return sections
    }

    /// What an import does with a file's entries.
    public struct Plan: Sendable, Equatable {
        /// Settings to set (values that differ from the current ones).
        public var settings: [Entry] = []
        /// Paths that differ from the current ones: set only when the
        /// person agrees.
        public var paths: [Entry] = []
        /// Shared folder settings of a file that names a folder, where they
        /// differ from the current ones: never set. (A file without a folder,
        /// such as an export from a machine that shared none, has nothing
        /// to share: its use_hdrv and hdrv_acc are left out, as unchanged.)
        public var sharedFolder: [String] = []
        /// Windows keys NP2A keeps as preferences (preferenceKeys).
        public var preferences: [Entry] = []
        /// Keys NP2A does not have, and hidden ones: never set.
        public var unknown: [String] = []
        /// Keys the other machine type has but this one's core lacks (the IDE
        /// settings in the PC-9801 machine): skipped.
        public var absent: [String] = []
        /// Keys whose values are the current ones already.
        public var unchanged: [String] = []
    }

    /// Sorts entries against the current settings of a machine type.
    public static func plan(_ entries: [Entry], current: [String: String], for kind: CoreKind) -> Plan {
        let catalog = CoreCatalog(kind)
        var plan = Plan()
        var shared: [Entry] = []
        for entry in entries {
            if preferenceKeys.contains(entry.key) {
                plan.preferences.append(entry)
                continue
            }
            guard let info = catalog.info(entry.key) else {
                if let shared = CoreCatalog.sharedInfo(entry.key), !shared.hidden {
                    plan.absent.append(entry.key)
                } else {
                    plan.unknown.append(entry.key)
                }
                continue
            }
            guard !info.hidden else {
                plan.unknown.append(entry.key)
                continue
            }
            if sharedFolderKeys.contains(entry.key) {
                shared.append(entry)
            } else if current[entry.key] == entry.value {
                plan.unchanged.append(entry.key)
            } else if info.isPath {
                plan.paths.append(entry)
            } else {
                plan.settings.append(entry)
            }
        }
        let namesFolder = shared.contains { $0.key == "hdrvroot" && !$0.value.isEmpty }
        for entry in shared {
            if namesFolder && normalized(entry.value) != normalized(current[entry.key]) {
                plan.sharedFolder.append(entry.key)
            } else {
                plan.unchanged.append(entry.key)
            }
        }
        return plan
    }

    /// A value as the core compares it: true and 1, false and 0 the same.
    private static func normalized(_ value: String?) -> String? {
        guard let value = value?.trimmingCharacters(in: .whitespaces) else { return nil }
        switch value.lowercased() {
        case "true": return "1"
        case "false": return "0"
        default: return Int(value).map(String.init) ?? value
        }
    }

    /// What setting entries did.
    public struct Outcome: Sendable, Equatable {
        /// Keys set.
        public var applied: [String] = []
        /// Entries the core did not take, as in the file.
        public var rejected: [Entry] = []
    }

    /// Sets each entry in session's core, which checks it; a rejected value
    /// leaves the setting as it was.
    public static func apply(_ entries: [Entry], to session: EmulatorSession) async -> Outcome {
        var outcome = Outcome()
        for entry in entries {
            do {
                try await session.setSetting(entry.key, to: entry.value)
                outcome.applied.append(entry.key)
            } catch {
                outcome.rejected.append(entry)
            }
        }
        return outcome
    }
}
