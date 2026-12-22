// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

/// A proposed PC-9821 configuration. Constructing it does not write the
/// machine, change the host backend, mount images or trigger a reset.
public struct RSWindows2000: Sendable {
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

    public func configuration(prepareIDE: Bool) -> MachineSettings {
        guard prepareIDE && canPrepareIDE else { return settings }
        var next = settings
        var switches = next[bytes: "DIPswtch"]
        guard switches.count > 1 else { return settings }
        switches[1] |= 0x20  // SW2-6 off, IDE present
        next[bytes: "DIPswtch"] = switches
        next.ideTypes[0] = .hardDisk
        next.ideTypes[1] = .cdrom
        next[bool: "IDE_BIOS"] = true
        next[bool: "AIDEBIOS"] = true
        return next
    }
}
