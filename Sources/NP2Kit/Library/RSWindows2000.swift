// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

public enum RSWindowAccelerator: Hashable, Sendable {
    case off, cirrus, npdisp
}

extension MachineSettings {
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
        case keep, mateX, pc9801_86, soundBlaster16
    }

    public let original: MachineSettings
    public let settings: MachineSettings

    /// Windows 2000 chooses its HAL and PCI support during installation.
    /// Keep the bus topology, accelerators, sound boards and attached media.
    public init?(_ current: MachineSettings) {
        guard current.kind == .pc9821 else { return nil }
        let catalog = CoreCatalog(.pc9821)
        guard catalog.hasFeature(.rs), catalog.has("rs_cpus"), catalog.has("rs_apic"),
              let index = catalog.cpuPresets.firstIndex(of: "RS (IA-32)"),
              let preset = catalog.cpuPresetSettings(index) else { return nil }
        original = current
        var next = MachineSettings(values: current.values.merging(preset) { _, new in new }, kind: .pc9821)
        next.model = .vx
        next.baseClock = .mhz2_5
        next.multiplier = 32
        next.memoryMB = max(current.memoryMB, 64)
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
        var switches = next[bytes: "DIPswtch"]
        guard switches.count > 1 else { return next }
        switches[1] |= 0x20  // SW2-6 off, IDE present
        next[bytes: "DIPswtch"] = switches
        next.ideTypes[0] = .hardDisk
        next.ideTypes[1] = .cdrom
        next[bool: "IDE_BIOS"] = true
        next[bool: "AIDEBIOS"] = true
        return next
    }
}
