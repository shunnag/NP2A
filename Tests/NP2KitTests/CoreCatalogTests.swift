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
