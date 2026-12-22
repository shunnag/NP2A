// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import Testing
import Foundation
@testable import NP2Kit

struct RSWindows2000Tests {
    @Test func manualTextTransfersAreOptional() throws {
        let catalog = CoreCatalog(.pc9821)
        #expect(catalog.has("rs_clip") == catalog.hasFeature(.rs))
        #expect(!CoreCatalog(.pc9801).has("rs_clip"))
        guard catalog.has("rs_clip") else { return }
        #expect(MachineSettings.takesEffectAtReset("rs_clip"))
        #expect(SettingsPane.input.resetKeys.contains("rs_clip"))
        var machine = MachineSettings(kind: .pc9821)
        #expect(!machine[bool: "rs_clip"])
        for enabled in [false, true] {
            machine[bool: "rs_clip"] = enabled
            let preset = try #require(RSWindows2000(machine))
            #expect(preset.settings[bool: "rs_clip"] == enabled)
        }
    }

    @Test func textTransfersUseWindowsUnicodeAndLineEndings() throws {
        let text = "日本語\r\nRS\nPC-98\r🌐"
        let expected = "日本語\nRS\nPC-98\n🌐"
        let bytes = try #require(RSTextTransfer.encode(text, limit: 36))
        #expect(bytes.count == 36)
        #expect(Array(bytes.prefix(2)) == [0xe5, 0x65])
        #expect(RSTextTransfer.decode(bytes) == expected)
        #expect(RSTextTransfer.encode(text, limit: 35) == nil)
        #expect(RSTextTransfer.encode("", limit: 100) == nil)
        #expect(RSTextTransfer.encode("a\0b", limit: 100) == nil)
        #expect(RSTextTransfer.decode(Data([0x41])) == nil)
        #expect(RSTextTransfer.decode(Data([0, 0])) == nil)
    }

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

    @Test func fastStorageIsOptionalAndRequiresReset() {
        let catalog = CoreCatalog(.pc9821)
        #expect(catalog.has("USENP2ST") == catalog.hasFeature(.rs))
        #expect(!CoreCatalog(.pc9801).has("USENP2ST"))
        guard catalog.has("USENP2ST") else { return }
        #expect(MachineSettings.takesEffectAtReset("USENP2ST"))
        #expect(SettingsPane.drives.resetKeys.contains("USENP2ST"))
        var machine = MachineSettings(kind: .pc9821)
        #expect(!machine[bool: "USENP2ST"])
        machine[bool: "USENP2ST"] = true
        #expect(MachineSettings(values: machine.values, kind: .pc9821)[bool: "USENP2ST"])
    }

    @Test func displayMutualExclusionAndModelRetention() {
        var legacy = MachineSettings(kind: .pc9801)
        let original = legacy
        legacy.rsWindowAccelerator = .npdisp
        #expect(legacy == original)
        let catalog = CoreCatalog(.pc9821)
        #expect(catalog.has("rs_nd2") == catalog.hasFeature(.rs))
        #expect(!CoreCatalog(.pc9801).has("rs_nd2"))
        guard catalog.has("rs_nd2") else { return }
        var machine = MachineSettings(kind: .pc9821)
        #expect(MachineSettings.takesEffectAtReset("rs_nd2"))
        #expect(SettingsPane.display.resetKeys.contains("rs_nd2"))
        machine[number: "CLGDTYPE"] = 0x102
        machine[bool: "USE_CLGD"] = true
        machine[bool: "rs_nd2"] = true
        #expect(machine.rsWindowAccelerator == .cirrus)
        machine.rsWindowAccelerator = .npdisp
        #expect(machine[bool: "rs_nd2"] && !machine[bool: "USE_CLGD"])
        #expect(MachineSettings(values: machine.values, kind: .pc9821).rsWindowAccelerator == .npdisp)
        machine.rsWindowAccelerator = .cirrus
        #expect(!machine[bool: "rs_nd2"] && machine[bool: "USE_CLGD"])
        #expect(machine[number: "CLGDTYPE"] == 0x102)
        machine.rsWindowAccelerator = .off
        #expect(!machine[bool: "USE_CLGD"] && !machine[bool: "rs_nd2"])
    }

    @Test func optionalBoardsDoNotReconfigureBusesOrUnrelatedJumpers() throws {
        guard CoreCatalog(.pc9821).hasFeature(.rs) else { return }
        let defaults = MachineSettings(kind: .pc9821)
        var current = defaults
        current[bool: "USE98PCI"] = true
        current[bool: "CLGDFCUR"] = true
        current[number: "opt86BRD"] = 0x40
        current[number: "optwssip"] = 5
        current.ideTypes = [.cdrom, .none, .hardDisk, .none]
        let plan = try #require(RSWindows2000(current))
        let driver = plan.configuration(prepareIDE: true, display: .npdisp, audio: .pc9801_86)
        #expect(driver.rsWindowAccelerator == .npdisp && driver[bool: "CLGDFCUR"])
        #expect(driver.soundBoardID == 0x04 && driver[number: "opt86BRD"] == defaults[number: "opt86BRD"])
        #expect(driver[number: "optwssip"] == 5)
        #expect(driver[bool: "USE98PCI"] && driver.ideTypes == current.ideTypes)
        #expect(RSWindows2000(driver)?.configuration(prepareIDE: false) == driver)
        let inbox = plan.configuration(prepareIDE: false, display: .cirrus, audio: .mateX)
        #expect(inbox.rsWindowAccelerator == .cirrus && !inbox[bool: "CLGDFCUR"])
        #expect(inbox[number: "CLGDTYPE"] == 0x5b)
        #expect(inbox.soundBoardID == 0x60 && inbox[number: "optwssip"] == defaults[number: "optwssip"])
        #expect(inbox[number: "opt86BRD"] == 0x40)
        #expect(inbox[bool: "USE98PCI"] && inbox.ideTypes == current.ideTypes)
    }

    @Test
    func sb16DefaultsAndMidiInterrupt() throws {
        guard CoreCatalog(.pc9821).hasFeature(.rs),
              CoreCatalog(.pc9821).hasFeature(.soundBlaster16) else { return }
        var current = MachineSettings(kind: .pc9821)
        current.soundBoardID = 4
        current[number: "optsb16p"] = 0xda
        current[number: "optsb16d"] = 0
        current[number: "optsb16i"] = 10
        current[bool: "USEMPU98"] = true
        current[number: "optMPU98"] = 0x82
        current[bool: "USE_SMPU"] = false
        let plan = try #require(RSWindows2000(current))
        #expect(!plan.midiUsesINT1)
        let sb = plan.configuration(prepareIDE: false, audio: .soundBlaster16)
        #expect(sb.soundBoardID == 0x41 && sb[number: "optsb16p"] == 0xd2)
        #expect(sb[number: "optsb16d"] == 3 && sb[number: "optsb16i"] == 5)
        #expect(sb[bool: "USEMPU98"] && sb[number: "optMPU98"] == 0x82)
        #expect(plan.configuration(prepareIDE: false)[number: "optsb16p"] == 0xda)
        for (enabled, switches) in [("USEMPU98", "optMPU98"), ("USE_SMPU", "opt_SMPU")] {
            current[bool: "USEMPU98"] = false
            current[bool: enabled] = true
            current[number: switches] = 0x81
            let conflict = try #require(RSWindows2000(current))
            #expect(conflict.midiUsesINT1)
            #expect(conflict.configuration(prepareIDE: false, audio: .soundBlaster16) == conflict.settings)
        }
    }
}
