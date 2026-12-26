// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

public enum RSWindowAccelerator: Hashable, Sendable {
    case off, cirrus, npdisp
}

extension CoreCatalog {
    /// The core-only export keeps the standard app's UI and restore policy.
    var hasRSSettings: Bool { hasFeature(.rs) }

    /// The Mac app starts and restores this profile. Keep the raw defaults
    /// for the core, partially populated INI files and reference programs.
    public var appDefaults: MachineSettings {
        if hasRSSettings, let settings = RSWindows2000.defaults { return settings }
        return defaults
    }
}

extension MachineSettings {
    /// A disabled PCI bus leaves the saved card count dormant.
    public var rsUsesPCI3D: Bool {
        kind == .pc9821 && self[bool: "USE98PCI"] && self[number: "rs_v2"] > 0
    }

    /// Use the same precedence as the reset path for a hand-edited INI.
    /// Changing the adapter preserves the previous Cirrus model.
    public var rsWindowAccelerator: RSWindowAccelerator {
        get {
            if self[bool: "USE_CLGD"] { return .cirrus }
            return self[bool: "rs_nd2"] ? .npdisp : .off
        }
        set {
            guard kind == .pc9821, CoreCatalog(kind).has("rs_nd2") else { return }
            self[bool: "USE_CLGD"] = newValue == .cirrus
            self[bool: "rs_nd2"] = newValue == .npdisp
        }
    }
}

/// A proposed PC-9821 configuration. Constructing it does not write the
/// machine, change the host backend, mount images or trigger a reset.
public struct RSWindows2000: Sendable {
    public enum Audio: Hashable, Sendable {
        case keep, mateX, pc9801_86, soundBlaster16, off
    }

    /// A sheet edits this selection until Apply. Opening the sheet on
    /// an existing installation preserves the boards and any extra RAM.
    public struct Selection: Equatable, Sendable {
        public var prepareIDE: Bool
        public var display: RSWindowAccelerator?
        public var audio: Audio
        public let restoreDefaults: Bool

        public init(restoreDefaults: Bool = false) {
            self.restoreDefaults = restoreDefaults
            prepareIDE = restoreDefaults
            display = restoreDefaults ? .cirrus : nil
            audio = restoreDefaults ? .pc9801_86 : .keep
        }
    }

    private static let memoryMB = 64
    public let original: MachineSettings
    public let settings: MachineSettings

    /// One source for a new PC-9821, Restore Defaults and --windows-2000.
    /// No disk paths or host permissions are part of this configuration.
    static let defaults = freshSettings(pci: false, selection: Selection(restoreDefaults: true))

    static func freshSettings(pci: Bool, selection: Selection) -> MachineSettings? {
        let audio = selection.audio
        var base = MachineSettings(kind: .pc9821)
        base[bool: "USE98PCI"] = pci
        base[bool: "use_hdrv"] = false
        base[bool: "usehdrvn"] = false
        base[bool: "rs_clip"] = false
        base.ideTypes = [.none, .none, .none, .none]
        if audio == .soundBlaster16 || audio == .off {
            base[bool: "USEMPU98"] = false
            base[bool: "USE_SMPU"] = false
        }
        if audio == .soundBlaster16 { base[bool: "optsb16A"] = false }
        guard let plan = Self(base) else { return nil }
        let next = plan.configuration(selection)
        guard next.rsWindowAccelerator == selection.display,
              audio != .soundBlaster16 || next.soundBoardID == 0x41 else { return nil }
        return next
    }

    /// Windows 2000 chooses its HAL and PCI support during installation.
    /// Keep the bus topology, accelerators, sound boards and attached media.
    public init?(_ current: MachineSettings) {
        guard current.kind == .pc9821 else { return nil }
        let catalog = CoreCatalog(.pc9821)
        guard catalog.hasFeature(.rs), catalog.has("rs_cpus"), catalog.has("rs_apic"),
              let index = catalog.cpuPresets.firstIndex(of: "RS-CPU (IA-32)"),
              let preset = catalog.cpuPresetSettings(index) else { return nil }
        original = current
        var next = MachineSettings(values: current.values.merging(preset) { _, new in new }, kind: .pc9821)
        next.model = .vx
        next.baseClock = .mhz2_5
        next.multiplier = 32
        next.memoryMB = max(current.memoryMB, Self.memoryMB)
        // SW3-8 suppresses extended memory even in the PC-9821 core.
        next.selectsV30 = false
        next.fpu = .softFloat
        next[number: "rs_cpus"] = 2
        next[bool: "rs_apic"] = true
        next[bool: "USE_BIOS"] = false
        next[number: "SYSIOMSK"] = 0xff00
        settings = next
    }

    /// Only offer to fill empty primary slots, never evict a configured
    /// drive or move a CD-ROM from another unit.
    public var canPrepareIDE: Bool {
        let slots = original.ideTypes
        guard slots.count == 4, slots[0] != .cdrom, slots[1] != .hardDisk,
              !slots.dropFirst(2).contains(.cdrom) else { return false }
        return !original.ideEnabled || slots[0] == .none || slots[1] == .none
            || !original[bool: "IDE_BIOS"] || !original[bool: "AIDEBIOS"]
    }

    /// The PC-98 WDM driver's default is IRQ 5 (INT1). Never disable a
    /// user's MIDI board or silently move it to a different interrupt.
    public var midiUsesINT1: Bool {
        func usesINT1(_ enabled: String, _ switches: String) -> Bool {
            original[bool: enabled] &&
                MPUSwitches(UInt8(clamping: original[number: switches])).interrupt == .int1
        }
        return usesINT1("USEMPU98", "optMPU98") || usesINT1("USE_SMPU", "opt_SMPU")
    }

    public func configuration(_ selection: Selection) -> MachineSettings {
        var next = configuration(prepareIDE: selection.prepareIDE, display: selection.display, audio: selection.audio)
        if selection.restoreDefaults { next.memoryMB = Self.memoryMB }
        return next
    }

    /// Only an explicit board choice changes the devices used by Windows.
    /// The Xe10 option names a specific model supported by the inbox driver.
    public func configuration(prepareIDE: Bool, display: RSWindowAccelerator? = nil,
                              audio: Audio = .keep) -> MachineSettings {
        var next = settings
        if let display {
            next.rsWindowAccelerator = display
            if display == .cirrus {
                next[number: "CLGDTYPE"] = 0x5b
                next[bool: "CLGDFCUR"] = false
            }
        }
        switch audio {
        case .keep: break
        case .off: next.soundBoardID = 0
        case .mateX:
            next.soundBoardID = 0x60
            next = next.restoringDefaults(of: BoardSection.mateXPCM.keys)
        case .pc9801_86:
            next.soundBoardID = 0x04
            next = next.restoringDefaults(of: BoardSection.pc9801_86.keys)
        case .soundBlaster16:
            if !midiUsesINT1 && CoreCatalog(.pc9821).hasFeature(.soundBlaster16) {
                next.soundBoardID = 0x41
                next[number: "optsb16p"] = 0xd2
                next[number: "optsb16i"] = 5
                next[number: "optsb16d"] = 3
            }
        }
        guard prepareIDE && canPrepareIDE else { return next }
        next.ideEnabled = true
        guard next.ideEnabled else { return next }
        next.ideTypes[0] = .hardDisk
        next.ideTypes[1] = .cdrom
        next[bool: "IDE_BIOS"] = true
        next[bool: "AIDEBIOS"] = true
        return next
    }
}
