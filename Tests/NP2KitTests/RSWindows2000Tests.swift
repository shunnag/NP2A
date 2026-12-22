// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import Testing
@testable import NP2Kit

struct RSWindows2000Tests {
    @Test func gatedByMachineAndBackend() {
        #expect(RSWindows2000(MachineSettings(kind: .pc9801)) == nil)
        #expect((RSWindows2000(MachineSettings(kind: .pc9821)) != nil) == CoreCatalog(.pc9821).hasFeature(.rs))
    }

    @Test(arguments: [false, true])
    func preserveBusesDrivesAndAudio(pci: Bool) throws {
        let catalog = CoreCatalog(.pc9821)
        guard catalog.hasFeature(.rs) else { return }
        var current = MachineSettings(kind: .pc9821)
        current.model = .epson
        current.baseClock = .mhz2_0
        current.multiplier = 4
        current[bool: "USE_BIOS"] = true
        current[bool: "USE98PCI"] = pci
        current[bool: "USE_CLGD"] = true
        current[number: "CLGDTYPE"] = pci ? 0xa0 : 0x5b
        current.soundBoardID = 0x60
        current.memoryMB = 120
        current.ideTypes = [.hardDisk, .hardDisk, .cdrom, .none]
        let plan = try #require(RSWindows2000(current))
        #expect(!plan.canPrepareIDE)
        let next = plan.configuration(prepareIDE: true)
        #expect(next == plan.settings)
        #expect(plan.original == current)
        #expect(next.memoryMB == 120)
        #expect(next.ideTypes == current.ideTypes)
        #expect(next[bool: "USE98PCI"] == pci)
        #expect(next.soundBoardID == 0x60)
        #expect(next[bool: "USE_CLGD"] && next[number: "CLGDTYPE"] == (pci ? 0xa0 : 0x5b))
        #expect(next.model == .vx && next.baseClock == .mhz2_5)
        #expect(next.multiplier == 32)
        #expect(next[number: "SYSIOMSK"] == 0xff00)
        #expect(next[number: "rs_cpus"] == 2 && next[bool: "rs_apic"])
        #expect(!next[bool: "USE_BIOS"])
        let i = try #require(EmulatorCore.cpuPreset(matching: next.values, kind: .pc9821))
        #expect(catalog.cpuPresets[i] == "RS (IA-32)")
        let allowed = Set(SettingsPane.cpuPresetKeys + ["rs_cpus", "rs_apic", "pc_model", "clk_base",
                                                      "clk_mult", "FPU_TYPE", "USE_BIOS", "SYSIOMSK"])
        #expect(Set(next.changes(from: current).map(\.key)).isSubset(of: allowed))
        #expect(RSWindows2000(next)?.settings == next)
    }

    @Test func onlyPrepareVacantSlotsWhenRequested() throws {
        guard CoreCatalog(.pc9821).hasFeature(.rs) else { return }
        var current = MachineSettings(kind: .pc9821)
        current.memoryMB = 16
        current.ideTypes = [.none, .none, .hardDisk, .none]
        current[bytes: "DIPswtch"] = [0xde, 0x55, 0xa5]
        let plan = try #require(RSWindows2000(current))
        #expect(plan.canPrepareIDE)
        let cpu = plan.configuration(prepareIDE: false)
        #expect(cpu.memoryMB == 64)
        #expect(!cpu.ideEnabled && cpu.ideTypes == current.ideTypes)
        let drives = plan.configuration(prepareIDE: true)
        #expect(drives.ideEnabled && drives[bool: "IDE_BIOS"] && drives[bool: "AIDEBIOS"])
        #expect(drives[bytes: "DIPswtch"] == [0xde, 0x75, 0xa5])
        #expect(drives.ideTypes == [.hardDisk, .cdrom, .hardDisk, .none])
        #expect(RSWindows2000(drives)?.configuration(prepareIDE: true) == drives)
        current.ideTypes = [.none, .none, .cdrom, .none]
        #expect(RSWindows2000(current)?.canPrepareIDE == false)
    }
}
