//
// CoreCatalogTests.swift: what each machine type's core offers, from the
// cores' tables.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

/// CoreCatalog reads the cores' static tables: no core runs.
@Suite struct CoreCatalogTests {
    /// The PC-9801 core's keys are a subset of the PC-9821 core's (the key
    /// universe), in the same order; both cores agree on what sharedInfo
    /// takes from either.
    @Test func thePC9801KeysAreASubset() throws {
        let pc9821 = CoreCatalog(.pc9821)
        let pc9801 = CoreCatalog(.pc9801)
        #expect(CoreCatalog.allKeys == pc9821.keys)
        #expect(Set(pc9801.keys).isSubset(of: Set(pc9821.keys)))
        #expect(pc9821.keys.filter(pc9801.has) == pc9801.keys)
        for key in pc9801.keys {
            let a = try #require(pc9821.info(key))
            let b = try #require(pc9801.info(key))
            #expect(a.kind == b.kind, "\(key)")
            if a.kind == .hex {
                #expect(a.size == b.size, "\(key)")
            }
            #expect(a.apply == b.apply, "\(key)")
            #expect(a.guestOwned == b.guestOwned, "\(key)")
            #expect(a.hidden == b.hidden, "\(key)")
            #expect(a.isPath == b.isPath, "\(key)")
        }
        for key in pc9821.keys {
            #expect(CoreCatalog.sharedInfo(key) == pc9821.info(key), "\(key)")
        }
        #expect(CoreCatalog.sharedInfo("NOSUCHKY") == nil)
    }

    /// Live, unused and absent keys: the PC-9821 core keeps but does not
    /// read the PC-9801 machine's graphics switches and 1.44 MB floppy
    /// switch; the PC-9801 core keeps the CPU's and FPU's settings it does
    /// not read, and lacks the IDE units 3 and 4, PCI and the like.
    @Test func availability() {
        let pc9821 = CoreCatalog(.pc9821)
        let pc9801 = CoreCatalog(.pc9801)
        #expect(Set(pc9821.keys.filter { pc9821.availability(of: $0) == .unused }) == ["GRCG_EGC", "color16b", "USE144FD"])
        for key in ["GRCG_EGC", "color16b", "USE144FD"] {
            #expect(pc9801.availability(of: key) == .live, "\(key)")
        }
        for key in ["FPU_TYPE", "cpu_fami"] {
            #expect(pc9821.availability(of: key) == .live, "\(key)")
            #expect(pc9801.availability(of: key) == .unused, "\(key)")
        }
        for key in ["HDD3FILE", "HDD4FILE", "IDE1TYPE", "USE98PCI"] {
            #expect(pc9821.availability(of: key) == .live, "\(key)")
            #expect(pc9801.availability(of: key) == .absent, "\(key)")
        }
        #expect(pc9801.availability(of: "NOSUCHKY") == .absent)
        #expect(pc9821.fpuTypes == FPUType.available)
        #expect(pc9801.fpuTypes.isEmpty)
    }

    /// Values: the PCI window accelerator needs the PC-9821 machine; the
    /// PC-9801 core takes 13 MB of extended memory at most.
    @Test func valueAvailability() {
        let pc9821 = CoreCatalog(.pc9821)
        let pc9801 = CoreCatalog(.pc9801)
        #expect(pc9821.valueAvailability(CoreCatalog.pciAcceleratorType, for: "CLGDTYPE") == .available)
        #expect(pc9801.valueAvailability(CoreCatalog.pciAcceleratorType, for: "CLGDTYPE") == .needsPC9821)
        #expect(pc9801.valueAvailability(0x5b, for: "CLGDTYPE") == .available)
        #expect(pc9821.valueAvailability(32, for: "ExMemory") == .available)
        #expect(pc9801.valueAvailability(32, for: "ExMemory") == .outOfRange)
        #expect(pc9801.valueAvailability(13, for: "ExMemory") == .available)
        #expect(pc9801.valueAvailability(1, for: "HDD3FILE") == .needsPC9821)
        #expect(pc9821.memoryChoices == pc9801.memoryChoices)
        #expect(pc9821.memoryChoices.allSatisfy { pc9821.valueAvailability($0, for: "ExMemory") == .available })
        #expect(pc9801.memoryChoices.filter { pc9801.valueAvailability($0, for: "ExMemory") == .available }
                == [0, 1, 3, 7, 11, 13])
    }

    /// DIP switch 3-8 selects the V30 and no extended memory; otherwise
    /// ExMemory counts up to the core's limit.
    @Test func extendedMemory() {
        #expect(!CoreCatalog.selectsV30(dipSwitches: [0x3e, 0x63, 0x7b]))
        #expect(CoreCatalog.selectsV30(dipSwitches: [0x3e, 0x63, 0xfb]))
        #expect(!CoreCatalog.selectsV30(dipSwitches: []))
        for kind in CoreKind.allCases {
            let catalog = CoreCatalog(kind)
            var settings = MachineSettings(kind: kind)
            settings.memoryMB = 64
            #expect(catalog.extendedMemoryMB(settings) == (kind == .pc9821 ? 64 : 13), "\(kind)")
            settings.memoryMB = 7
            #expect(catalog.extendedMemoryMB(settings) == 7, "\(kind)")
            var dip = settings[bytes: "DIPswtch"]
            #expect(dip.count == 3)
            dip[2] |= 0x80
            settings[bytes: "DIPswtch"] = dip
            #expect(catalog.extendedMemoryMB(settings) == 0, "\(kind)")
            #expect(settings.memoryMB == 7, "the stored value is kept")
        }
    }

    /// SW2-6 is inverted on screen. It never turns SASI into IDE.
    @Test(arguments: CoreKind.allCases) func ideControllerSwitch(kind: CoreKind) throws {
        var settings = CoreCatalog(kind).defaults
        #expect(settings.ideEnabled == (kind == .pc9821))
        var switches = settings[bytes: "DIPswtch"]
        try #require(switches.count == 3)
        switches[1] &= ~0x20
        settings[bytes: "DIPswtch"] = switches
        #expect(!settings.ideEnabled)
        switches[1] |= 0x20
        settings[bytes: "DIPswtch"] = switches
        #expect(settings.ideEnabled == (kind == .pc9821))
    }

    /// A mixed pane can restore one side without writing the other. The
    /// output volume is shared, the audio buffer belongs to the machine.
    @MainActor
    @Test(arguments: CoreKind.allCases) func restoreByScope(kind: CoreKind) {
        let store = MemoryPreferenceStore()
        let preferences = AppPreferences(store: store)
        preferences.machineMode = kind
        preferences.volume = 0.25
        preferences.resume = true
        var settings = MachineSettings(kind: kind)
        settings.bufferMilliseconds = settings.bufferMilliseconds == 80 ? 100 : 80
        settings[text: "fontfile"] = "/font.bmp"
        let edited = settings
        let pane = SettingsPane.sound
        #expect(!pane.isAtDefaults(settings, preferences, scope: .shared))
        #expect(!pane.isAtDefaults(settings, preferences, scope: .machine))
        #expect(!pane.restoreTakesEffectAtReset(settings, scope: .shared))
        #expect(pane.restoreTakesEffectAtReset(settings, scope: .machine))

        pane.restoreDefaults(&settings, preferences, scope: .shared)
        #expect(settings == edited)
        #expect(pane.isAtDefaults(settings, preferences, scope: .shared))
        #expect(!pane.isAtDefaults(settings, preferences))
        #expect(AppPreferences(store: store).volume == AppPreferences.defaults.volume)

        preferences.volume = 0.25
        pane.restoreDefaults(&settings, preferences, scope: .machine)
        #expect(pane.isAtDefaults(settings, preferences, scope: .machine))
        #expect(!pane.isAtDefaults(settings, preferences))
        #expect(settings.bufferMilliseconds == CoreCatalog(kind).defaults.bufferMilliseconds)
        #expect(settings[text: "fontfile"] == "/font.bmp")
        #expect(AppPreferences(store: store).volume == 0.25)

        pane.restoreDefaults(&settings, preferences)
        #expect(pane.isAtDefaults(settings, preferences))
        #expect(preferences.machineMode == kind)
        #expect(preferences.resume)
    }

    @MainActor
    @Test(arguments: CoreKind.allCases) func externalROMDefaults(kind: CoreKind) {
        let catalog = CoreCatalog(kind)
        let raw = catalog.defaults
        var settings = catalog.appDefaults
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        let on = ["FONT_ROM", "SND_ROM", "GPIB_ROM", "SCSI_ROM"] + (kind == .pc9821 ? ["PCI_ROM"] : [])
        let off = kind == .pc9821 ? ["USE_BIOS", "IDE_BIOS"] : ["USE_BIOS"]
        let pane = SettingsPane.general
        for key in on + off {
            #expect(pane.restoredKeys(in: kind).contains(key))
            #expect(pane.resetKeys.contains(key))
            #expect(raw[bool: key] == on.contains(key))
            #expect(settings[bool: key] == on.contains(key))
            settings[bool: key] = !on.contains(key)
        }
        let edited = settings
        SettingsPane.drives.restoreDefaults(&settings, preferences)
        SettingsPane.advanced.restoreDefaults(&settings, preferences)
        pane.restoreDefaults(&settings, preferences, scope: .shared)
        #expect(settings == edited)
        #expect(pane.restoreTakesEffectAtReset(settings, scope: .machine))
        pane.restoreDefaults(&settings, preferences, scope: .machine)
        #expect(settings == catalog.appDefaults)
    }

    /// On Drives the only shared option is remounting floppies. The
    /// PC-9801 edits its floppy hardware, the PC-9821 its IDE units.
    @MainActor
    @Test(arguments: CoreKind.allCases) func restoreDriveSettings(kind: CoreKind) {
        let pane = SettingsPane.drives
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        preferences.machineMode = kind
        preferences.remountFloppies.toggle()
        let defaults = CoreCatalog(kind).appDefaults
        var settings = defaults
        switch kind {
        case .pc9801: settings[bool: "USE144FD"].toggle()
        case .pc9821: settings.ideTypes[0] = .cdrom
        }
        let edited = settings
        pane.restoreDefaults(&settings, preferences, scope: .shared)
        #expect(settings == edited)
        #expect(preferences.remountFloppies == AppPreferences.defaults.remountFloppies)
        #expect(pane.restoreTakesEffectAtReset(settings, scope: .machine))
        preferences.remountFloppies.toggle()
        pane.restoreDefaults(&settings, preferences, scope: .machine)
        #expect(settings == defaults)
        #expect(preferences.remountFloppies != AppPreferences.defaults.remountFloppies)
        #expect(preferences.machineMode == kind)
    }

    /// An imported ini can contain non-default values behind locks. No
    /// restore action should touch them or offer to reset the machine for
    /// them, even if the same pane has other, editable values to restore.
    @MainActor
    @Test(arguments: CoreKind.allCases) func restorePreservesLockedSettings(kind: CoreKind) throws {
        let catalog = CoreCatalog(kind)
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        preferences.machineMode = kind
        let unused = catalog.keys.filter { catalog.availability(of: $0) == .unused }
        var saved = catalog.appDefaults
        for key in unused {
            let original = try #require(saved[value: key], "\(key)")
            let replacement: String = try #require(SettingValue.alternative(to: original, for: key, kind: kind), "\(key)")
            saved[value: key] = replacement
        }
        #expect(saved.keysDifferingFromDefaults(unused) == unused)
        for pane in SettingsPane.allCases {
            let live = pane.coreKeys.filter { catalog.availability(of: $0) == .live && !SettingsPane.keptKeys.contains($0) }
            var edited = saved
            for key in live {
                let original = try #require(edited[value: key], "\(key)")
                let replacement: String = try #require(SettingValue.alternative(to: original, for: key, kind: kind), "\(key)")
                edited[value: key] = replacement
            }
            for scope in [SettingsPane.RestoreScope.shared, .machine, .all] {
                #expect(pane.isAtDefaults(saved, preferences, scope: scope), "\(pane) \(scope)")
                #expect(!pane.restoreTakesEffectAtReset(saved, scope: scope), "\(pane) \(scope)")
                var result = edited
                pane.restoreDefaults(&result, preferences, scope: scope)
                #expect(result.changes(from: scope == .shared ? edited : saved).map(\.key).isEmpty, "\(pane) \(scope)")
                #expect(preferences.machineMode == kind)
            }
        }
    }

    /// Keys in any case, as the core's ini reader matches them.
    @Test func keySpellings() {
        let pc9801 = CoreCatalog(.pc9801)
        #expect(pc9801.canonicalKey("exmemory") == "ExMemory")
        #expect(pc9801.canonicalKey("hdd3file") == nil)
        #expect(CoreCatalog(.pc9821).canonicalKey("hdd3file") == "HDD3FILE")
        #expect(CoreCatalog.universalKey("hdd3file") == "HDD3FILE")
        #expect(CoreCatalog.universalKey("nosuchky") == nil)
    }

    /// The section, the file names, the exported keys, the defaults, the
    /// sound boards and the drives of each machine type.
    @Test(arguments: CoreKind.allCases) func machineType(kind: CoreKind) throws {
        let catalog = CoreCatalog(kind)
        #expect(catalog.settingsSection == kind.settingsSection)
        #expect(kind.settingsSection == (kind == .pc9821 ? "NP2A" : "NP2A.PC9801"))
        #expect(kind.fileSuffix == (kind == .pc9821 ? "" : ".pc9801"))
        #expect(kind.rawValue == (kind == .pc9821 ? "pc9821" : "pc9801"))
        #expect(catalog.exportedKeys == catalog.keys.filter { catalog.info($0)?.hidden == false })
        #expect(!catalog.exportedKeys.contains("biospath"))
        #expect(catalog.defaults == MachineSettings(kind: kind))
        #expect(catalog.defaults.kind == kind)
        for key in catalog.keys {
            #expect(catalog.defaultValue(key) != nil, "\(key)")
        }
        #expect(Set(catalog.machineSettingsKeys).isSubset(of: Set(catalog.keys)))
        #expect(catalog.soundBoards == SoundBoard.all.filter { $0.isAvailable(in: kind) })
        #expect(catalog.soundBoards == CoreCatalog(.pc9821).soundBoards)
        let scsi = (0..<4).map { DiskSlot.scsi($0) }
        switch kind {
        case .pc9821:
            #expect(catalog.hardDiskSlots == (0..<4).map { DiskSlot.ide($0) } + scsi)
            #expect(catalog.ideTypeKeys == DiskSlot.ideTypeKeys)
            #expect(catalog.imagePathKeys == DiskSlot.imagePathKeys)
            #expect(catalog.hasCDDrive)
            #expect(!catalog.cpuPresets.isEmpty)
        case .pc9801:
            #expect(catalog.hardDiskSlots == [.ide(0), .ide(1)] + scsi)
            #expect(catalog.ideTypeKeys.isEmpty)
            #expect(catalog.imagePathKeys == DiskSlot.imagePathKeys.filter { !["HDD3FILE", "HDD4FILE"].contains($0) })
            #expect(!catalog.hasCDDrive)
        }
    }
}
