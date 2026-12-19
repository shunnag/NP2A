//
// CoreCatalog.swift: what each machine type's core offers.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// The metadata of one machine type's core (CoreKind): its settings with
/// their metadata and defaults, its CPU presets and features, and what the
/// Settings window, the drives and settings files can offer in that mode.
/// Read once per process from the core's static table; no core needs to be
/// running.
///
/// The key universe (allKeys) is the PC-9821 core's table: the PC-9801
/// core's keys are a subset of it (Scripts/check-settings-map,
/// CoreCatalogTests). In a machine type, a key of the universe is live,
/// unused (the core keeps the value in its section of np2a.ini but does not
/// read it: NP2A_SETTING_UNUSED_BY_CORE) or absent (the core has no such
/// setting: it is never written to that core or its section). Panes show
/// unused and absent keys disabled with an explanation, never hidden.
public struct CoreCatalog: Sendable, Hashable {
    public let kind: CoreKind

    public init(_ kind: CoreKind) {
        self.kind = kind
    }

    /// What a key of the universe is in a machine type.
    public enum Availability: Sendable, Equatable {
        /// The core has the setting and reads it.
        case live
        /// The core keeps the setting but does not read it: only the other
        /// machine type's core does.
        case unused
        /// The core has no such setting.
        case absent
    }

    /// Whether a value of a setting is usable in a machine type.
    public enum ValueAvailability: Sendable, Equatable {
        case available
        /// Only the PC-9821 machine type has what the value selects (the
        /// PCI CL-GD5446 window accelerator; any value of a key the PC-9801
        /// core lacks).
        case needsPC9821
        /// Outside the range or choices the core takes (extended memory
        /// above 13 MB in the PC-9801 machine type).
        case outOfRange
    }

    /// One core's table, read once.
    struct Table: Sendable {
        let keys: [String]
        let infos: [String: SettingInfo]
        let defaults: [String: String]
        /// Lower-cased key to key: the core matches keys in any case.
        let canonical: [String: String]
        let cpuPresets: [String]
        let otherKeys: [String]
        let machineSettingsKeys: [String]
        let exportedKeys: [String]

        init(_ kind: CoreKind) {
            keys = EmulatorCore.settingKeys(kind: kind)
            var infos: [String: SettingInfo] = [:]
            var defaults: [String: String] = [:]
            for key in keys {
                infos[key] = EmulatorCore.settingInfo(key, kind: kind)
                defaults[key] = EmulatorCore.settingDefault(key, kind: kind)
            }
            self.infos = infos
            self.defaults = defaults
            canonical = Dictionary(keys.map { ($0.lowercased(), $0) }, uniquingKeysWith: { a, _ in a })
            cpuPresets = EmulatorCore.cpuPresets(kind: kind)
            // Every key the Settings window shows that has no property of
            // its own in MachineSettings: all but the hidden ones (dead or
            // without effect) and the paths of disk images, which the Drives
            // pane attaches through bookmarks and Restore Defaults never
            // touches.
            otherKeys = keys.filter { key in
                guard !MachineSettings.typedKeys.contains(key), !DiskSlot.imagePathKeys.contains(key),
                      let info = infos[key] else { return false }
                return !info.hidden
            }
            machineSettingsKeys = MachineSettings.typedKeys.filter { infos[$0] != nil } + otherKeys
            exportedKeys = keys.filter { !(infos[$0]?.hidden ?? true) }
        }
    }

    private static let pc9821Table = Table(.pc9821)
    private static let pc9801Table = Table(.pc9801)

    var table: Table {
        switch kind {
        case .pc9821: Self.pc9821Table
        case .pc9801: Self.pc9801Table
        }
    }

    // MARK: The key universe

    /// Every key of either machine type, in the PC-9821 core's order (its
    /// table has them all).
    public static var allKeys: [String] { pc9821Table.keys }

    /// The spelling of a key of either machine type matched in any case, or
    /// nil for a key neither has.
    public static func universalKey(_ key: String) -> String? { pc9821Table.canonical[key.lowercased()] }

    /// What both machine types agree on about a key, from whichever core has
    /// it: its kind (decimal, hexadecimal ...), the width of a hexadecimal
    /// value, when a change applies, and whether it is hidden, a path or
    /// guest-owned (CoreCatalogTests checks that the cores agree). Not its
    /// range, choices, default or the unused flag: those are per machine
    /// type (info(_:)). nil for a key neither core has.
    public static func sharedInfo(_ key: String) -> SettingInfo? {
        pc9821Table.infos[key] ?? pc9801Table.infos[key]
    }

    // MARK: Settings

    /// The core's keys, in its table's order (the order of its section of
    /// np2a.ini).
    public var keys: [String] { table.keys }

    /// What a setting of this core holds and when a change takes effect, or
    /// nil for a key it lacks.
    public func info(_ key: String) -> SettingInfo? { table.infos[key] }

    /// The value of a setting on a core started without np2a.ini, as INI
    /// text, or nil for a key it lacks.
    public func defaultValue(_ key: String) -> String? { table.defaults[key] }

    /// Whether the core has the key.
    public func has(_ key: String) -> Bool { table.infos[key] != nil }

    /// The core's spelling of a key matched in any case, as the core's ini
    /// reader matches it; nil for a key it lacks.
    public func canonicalKey(_ key: String) -> String? { table.canonical[key.lowercased()] }

    public func availability(of key: String) -> Availability {
        guard let info = table.infos[key] else { return .absent }
        return info.unusedByCore ? .unused : .live
    }

    /// The core's section of np2a.ini: [NP2A] or [NP2A.PC9801].
    public var settingsSection: String { kind.settingsSection }

    /// The keys a settings file export writes: every key the core keeps but
    /// the hidden ones (biospath, keys nothing reads), which an import does
    /// not take.
    public var exportedKeys: [String] { table.exportedKeys }

    /// Whether value is usable for key in this machine type. Its range and
    /// choices are this core's (ExMemory: 0...4000 MB in the PC-9821 core,
    /// 0...13 in the PC-9801 one); beyond them, the PC-9801 core's window
    /// accelerator has no PCI (every PCI path of wab/cirrus_vga.c is under
    /// SUPPORT_PCI, which only the PC-9821 core has), so CLGDTYPE A0h, the
    /// PCI CL-GD5446, needs the PC-9821 machine type. A stored value that is
    /// not available is shown as it is, not changed.
    public func valueAvailability(_ value: Int, for key: String) -> ValueAvailability {
        guard let info = info(key) else { return .needsPC9821 }
        if kind == .pc9801, key == "CLGDTYPE", value == Self.pciAcceleratorType {
            return .needsPC9821
        }
        if !info.choices.isEmpty {
            return info.choices.contains(where: { Int(truncatingIfNeeded: $0) == value }) ? .available : .outOfRange
        }
        guard Int64(value) >= info.minimum, value < 0 || UInt64(value) <= info.maximum else { return .outOfRange }
        return .available
    }

    /// CLGDTYPE of the PC-9821's built-in PCI CL-GD5446 (CIRRUS_98ID_PCI in
    /// wab/cirrus_vga_extern.h).
    public static let pciAcceleratorType = 0xA0

    // MARK: Machine settings

    /// The core's defaults, as on a machine started without np2a.ini.
    public var defaults: MachineSettings { MachineSettings.defaults(kind) }

    /// The np2a.ini keys MachineSettings reads and writes in this machine
    /// type: the typed ones this core has (USEFMGEN only with fmgen, the IDE
    /// types and the game port only in the PC-9821 core), then otherKeys.
    public var machineSettingsKeys: [String] { table.machineSettingsKeys }

    /// Every other key of this core that the Settings window shows: all but
    /// the hidden ones and the paths of disk images.
    public var otherKeys: [String] { table.otherKeys }

    /// Choices of extended memory (MB): the Memory menu of NP2kai for
    /// Windows (windows/menu.cpp, IDM_MEM640...IDM_MEM10246). The same list
    /// in both machine types; valueAvailability(_:for: "ExMemory") says which
    /// the core takes (the PC-9801 core: 13 MB at most).
    public var memoryChoices: [Int] { [0, 1, 3, 7, 11, 13, 16, 32, 64, 120, 230, 512, 1024] }

    /// Whether DIP switch 3-8 (DIPswtch, byte 2 bit 7) is on: the CPU is a
    /// V30 (pccore.c sets CPUTYPE_V30) and the machine has no extended
    /// memory. The source applies this in both builds; the PC-9801 machine
    /// type offers it as its CPU choice (80286 or V30).
    public static func selectsV30(dipSwitches: [UInt8]) -> Bool {
        dipSwitches.count > 2 && dipSwitches[2] & 0x80 != 0
    }

    /// The extended memory the machine gets at its next reset, in MB: none
    /// while DIP switch 3-8 selects the V30 (pccore.c; the stored ExMemory
    /// is kept and counts again without it), else ExMemory, at most this
    /// core's limit.
    public func extendedMemoryMB(_ settings: MachineSettings) -> Int {
        if Self.selectsV30(dipSwitches: settings[bytes: "DIPswtch"]) { return 0 }
        let limit = info("ExMemory").map { Int(clamping: $0.maximum) } ?? 0
        return min(max(settings.memoryMB, 0), limit)
    }

    /// The FPU types the machine type offers: those this build includes in
    /// the PC-9821 machine, none in the PC-9801 one (its core does not read
    /// FPU_TYPE).
    public var fpuTypes: [FPUType] { availability(of: "FPU_TYPE") == .live ? FPUType.available : [] }

    /// The sound boards this core can emulate (the same list in both machine
    /// types in this build: design §5.2).
    public var soundBoards: [SoundBoard] { SoundBoard.all.filter { $0.isAvailable(in: kind) } }

    // MARK: Drives

    /// The hard disk slots: IDE units 0-3 and SCSI IDs 0-3 in the PC-9821
    /// machine; the two SASI units (slots .ide(0) and .ide(1)) and SCSI IDs
    /// 0-3 in the PC-9801 machine, which has no IDE controller.
    public var hardDiskSlots: [DiskSlot] {
        let scsi = (0..<4).map { DiskSlot.scsi($0) }
        switch kind {
        case .pc9821: return (0..<4).map { DiskSlot.ide($0) } + scsi
        case .pc9801: return [.ide(0), .ide(1)] + scsi
        }
    }

    /// Whether the machine has a CD-ROM drive (an IDE unit; the PC-9801
    /// machine has none).
    public var hasCDDrive: Bool { kind == .pc9821 }

    /// np2a_cd_drive reports the first connected CD unit. np2a_hdd_set
    /// rejects *all* such units until reset, even when the next assignment
    /// in the editor is already Hard Disk.
    public func isCDUnit(_ unit: Int, cdDrive: Int?, settingsAtReset: [String: String]) -> Bool {
        guard hasCDDrive, let first = cdDrive, DiskSlot.ideTypeKeys.indices.contains(unit) else { return false }
        return unit == first || (unit > first &&
            settingsAtReset[DiskSlot.ideTypeKeys[unit]] == String(IDEDeviceType.cdrom.rawValue))
    }

    /// Whether the machine can use images of a kind at all: CD-ROM images
    /// need a CD-ROM drive.
    public func canUse(_ images: DiskImageKind) -> Bool {
        images != .cdrom || hasCDDrive
    }

    /// The entries of the Hard Disk menus (the Drives menu, the toolbar), in
    /// the order of NP2kai for Windows' menus: the IDE units (the CD-ROM
    /// drive, cdDrive, in its unit's place; a unit set to none only while
    /// it still has an image, attached), or the two SASI units of the
    /// PC-9801 machine, always, as its Windows SASI menu lists them; then
    /// SCSI IDs 0-3. ideTypes: the IDE unit types (IDE1TYPE...), ignored by
    /// a machine without IDE units.
    public func hardDiskMenuEntries(ideTypes: [IDEDeviceType], cdDrive: Int?,
                                    attached: Set<DiskSlot>, settingsAtReset: [String: String] = [:]) -> [HardDiskMenuEntry] {
        let hasIDE = !ideTypeKeys.isEmpty
        var entries: [HardDiskMenuEntry] = []
        var scsi: [HardDiskMenuEntry] = []
        for slot in hardDiskSlots {
            switch slot {
            case .ide where !hasIDE:
                entries.append(.hardDisk(slot))
            case .ide(let unit) where unit == cdDrive:
                entries.append(.cd(unit: unit))
            case .ide(let unit):
                guard !isCDUnit(unit, cdDrive: cdDrive, settingsAtReset: settingsAtReset) else { continue }
                if (ideTypes.indices.contains(unit) && ideTypes[unit] == .hardDisk) || attached.contains(slot) {
                    entries.append(.hardDisk(slot))
                }
            case .scsi:
                scsi.append(.hardDisk(slot))
            }
        }
        return entries + scsi
    }

    /// The keys of the IDE unit types (none in the PC-9801 machine).
    public var ideTypeKeys: [String] { DiskSlot.ideTypeKeys.filter(has) }

    /// The keys of the disk image paths this core has.
    public var imagePathKeys: [String] { DiskSlot.imagePathKeys.filter(has) }

    /// The slots that a list of hard disk images fills, in order
    /// (DiskSlot.attachOrder(ideTypes:kind:)).
    public func attachOrder(ideTypes: [String?]) -> [DiskSlot] {
        DiskSlot.attachOrder(ideTypes: ideTypes, kind: kind)
    }

    // MARK: Core

    public var apiVersion: Int { EmulatorCore.apiVersion(kind: kind) }
    public var coreVersion: String { EmulatorCore.coreVersion(kind: kind) }
    public func hasFeature(_ feature: CoreFeature) -> Bool { EmulatorCore.hasFeature(feature, kind: kind) }

    /// Names of the core's CPU type presets (NP2kai for Windows' Configure
    /// dialog), in order; not localised.
    public var cpuPresets: [String] { table.cpuPresets }

    /// The CPUID settings a preset sets (EmulatorCore.cpuPresetSettings(_:kind:)).
    public func cpuPresetSettings(_ index: Int) -> [String: String]? {
        EmulatorCore.cpuPresetSettings(index, kind: kind)
    }

    /// Index into cpuPresets of the preset the CPUID settings in values
    /// match, or nil (custom).
    public func cpuPreset(matching values: [String: String]) -> Int? {
        EmulatorCore.cpuPreset(matching: values, kind: kind)
    }
}

/// An entry of the Hard Disk menus (CoreCatalog.hardDiskMenuEntries).
public enum HardDiskMenuEntry: Hashable, Sendable, Identifiable {
    case hardDisk(DiskSlot)
    /// The CD-ROM drive, in IDE unit unit.
    case cd(unit: Int)

    public var id: Self { self }
}
