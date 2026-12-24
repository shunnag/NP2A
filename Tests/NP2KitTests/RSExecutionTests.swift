// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import Foundation
import NP2CoreAPI
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct RSExecutionTests {
        @Test func clockProfiles() {
            var s = MachineSettings(kind: .pc9821)
            s.baseClock = .mhz2_5
            s.multiplier = 8
            #expect(s.multiplierChoices(rsProfile: false) == MachineSettings.multiplierChoices)
            #expect(s.multiplierChoices(rsProfile: true).suffix(6) == [256, 320, 384, 407, 512, 768])
            s.multiplier = 407
            #expect(abs(s.cpuMHz - 1000.2432) < 0.0001)
            #expect(s.multiplierChoices(rsProfile: false).last == 407)
            s.multiplier = 2048
            #expect(s.effectiveMultiplier == 1747)
            #expect(s.values["clk_mult"] == "2048")
            s.baseClock = .mhz2_0
            #expect(s.effectiveMultiplier == 2048)
            #expect(s.multiplierChoices(rsProfile: true).suffix(4) == [501, 512, 768, 2048])
            #expect(!MachineSettings(kind: .pc9801).multiplierChoices(rsProfile: true).contains(512))
        }

        @Test(arguments: CoreKind.allCases)
        func switchWithoutReset(_ kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let api = kind.api.pointee
            var empty = np2a_rs_status()
            #expect(api.rs_get_status(&empty) == NP2A_ERROR_STATE)
            #expect(api.rs_select(NP2A_RS_PORTABLE) == NP2A_ERROR_STATE)
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.rsBackend = .portable
            configuration.deterministic = true
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            if !EmulatorCore.hasFeature(.rs, kind: kind) {
                #expect(core.rsStatus == nil)
                #expect(throws: EmulatorError.invalidState) { try core.selectRSBackend(.automatic) }
                return
            }
            #expect(kind == .pc9821)
            #expect(core.rsStatus?.requested == .portable)
            #expect(api.rs_select(np2a_rs_backend(rawValue: 99)) == NP2A_ERROR_INVALID_ARGUMENT)
            core.run(frames: 12)
            let old = try #require(core.rsStatus)
            #expect(old.scalar > 0)
            #expect(old.runs == 0)
            #expect(old.batches == 0 && old.parallel == 0 && old.jobs == 0)
            #expect(old.userBatches == 0 && old.userParallel == 0)
            #expect(old.peak == 0 && old.conflicts == 0)
            for mode in [RSBackend.automatic, .hvf, .turbo, .tso, .portable] {
                let before = core.frameCount
                let status = try core.selectRSBackend(mode)
                #expect(status.requested == mode)
                #expect(status.boost == 0 && status.boostSaved == 0 && status.boostLimited == 0)
                #expect(status.scalar >= old.scalar)
                #expect(!status.vm || status.jit)
                #expect(!status.tso || (status.vm && mode == .tso))
                if mode == .portable { #expect(!status.jit) }
                #expect(core.frameCount == before)
                core.run(frames: 3)
                #expect(core.frameCount == before + 3)
                // This fixture selects a legacy guest profile.
                #expect(core.rsStatus?.boost == 0)
            }
        }

        @Test func silentFastForwardSuspendsOnlyTheAdaptiveBoost() throws {
            guard EmulatorCore.hasFeature(.rs, kind: .pc9821) else { return }
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let configuration = library.configuration(for: .pc9821, rsBackend: .turbo)
            let core = try EmulatorCore(configuration: configuration)
            let start = core.frameCount
            core.run(frames: 5)
            let before = try #require(core.rsStatus)
            #expect(before.requested == .turbo)
            if before.jit { #expect(before.boost > 0) }
            core.setAudioFastForward(true)
            core.run(frames: 6)
            let advancing = try #require(core.rsStatus)
            #expect(advancing.requested == .turbo)
            #expect(advancing.boost == 0)
            #expect(advancing.boostSaved == before.boostSaved)
            #expect(advancing.boostLimited == before.boostLimited)
            core.setAudioFastForward(false)
            core.runFrame()
            let after = try #require(core.rsStatus)
            #expect(after.requested == .turbo && after.jit == before.jit)
            if after.jit { #expect(after.boost > 0) }
            #expect(core.frameCount == start + 12)
        }

        @Test func firstUseRespectsExistingTypes() throws {
            guard EmulatorCore.hasFeature(.rs, kind: .pc9821) else { return }
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            #expect(library.configuration(for: .pc9801, rsBackend: .portable).rsBackend == nil)
            #expect(library.configuration(for: .pc9821).initialSettings.isEmpty)
            let fresh = library.configuration(for: .pc9821, rsBackend: .automatic)
            let catalog = CoreCatalog(.pc9821)
            let profile = try #require(RSWindows2000.defaults)
            #expect(fresh.initialSettings.map(\.key) == profile.changes(from: catalog.defaults).map(\.key))
            let names = CoreCatalog(.pc9821).cpuPresets
            let rs = try #require(names.firstIndex(of: "RS-CPU (IA-32)"))
            let original = try #require(names.firstIndex(of: "Intel Pentium III"))
            do {
                let core = try EmulatorCore(configuration: fresh)
                #expect(core.currentCPUPreset == rs)
                let active = MachineSettings(values: Dictionary(uniqueKeysWithValues: catalog.machineSettingsKeys.compactMap { key in
                    core.setting(key).map { (key, $0) }
                }), kind: .pc9821)
                #expect(active == profile)
                #expect(core.rsStatus?.processors == 2 && core.rsStatus?.hasAPIC == true)
                #expect(core.rsStatus?.requested == .automatic)
                #expect(active.ideEnabled && active[bool: "IDE_BIOS"] && active[bool: "AIDEBIOS"])
                #expect(active.ideTypes == [.hardDisk, .cdrom, .none, .none])
                #expect(!active[bool: "USE_BIOS"] && !active[bool: "USE98PCI"])
                #expect(catalog.extendedMemoryMB(active) == 64 && active.fpu == .softFloat)
                #expect(active.multiplier == 32 && active.baseClock == .mhz2_5)
                #expect(active.rsWindowAccelerator == .cirrus && active[number: "CLGDTYPE"] == 0x5b)
                #expect(active.soundBoardID == 4 && active[number: "SYSIOMSK"] == 0xff00)
                try core.setSetting("rs_cpus", to: "1")
                try core.setSetting("rs_apic", to: "false")
                try core.setSetting("clk_mult", to: "8")
                try core.applyCPUPreset(original)
                try core.saveSettings()
            }
            let existing = library.configuration(for: .pc9821, rsBackend: .portable)
            #expect(existing.initialSettings.isEmpty)
            do {
                let core = try EmulatorCore(configuration: existing)
                #expect(core.currentCPUPreset == original)
                #expect(core.rsStatus?.requested == .portable)
                #expect(core.rsStatus?.processors == 1 && core.rsStatus?.hasAPIC == false)
                #expect(core.setting("clk_mult") == "8")
            }
            try " [np2a] \r\n".write(to: library.settingsFile, atomically: true, encoding: .utf8)
            #expect(library.configuration(for: .pc9821, rsBackend: .automatic).initialSettings.isEmpty)
            try "[NP2A.PC9801]\n".write(to: library.settingsFile, atomically: true, encoding: .utf8)
            #expect(library.configuration(for: .pc9821, rsBackend: .automatic).initialSettings == fresh.initialSettings)
        }

        @Test func optionalAPICIsIndependentOfTheProcessorCount() throws {
            #expect(EmulatorCore.settingInfo("rs_apic", kind: .pc9801) == nil)
            guard EmulatorCore.hasFeature(.rs, kind: .pc9821) else {
                #expect(EmulatorCore.settingInfo("rs_apic", kind: .pc9821) == nil)
                return
            }
            #expect(MachineSettings.takesEffectAtReset("rs_apic"))
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let pic = base.appending(path: "pic.np2s")
            let apic = base.appending(path: "apic.np2s")
            do {
                let core = try EmulatorCore(configuration: library.configuration(for: .pc9821, rsBackend: .automatic))
                #expect(core.setting("rs_apic") == "true")
                try core.setSetting("rs_cpus", to: "1")
                try core.setSetting("rs_apic", to: "false")
                core.reset()
                #expect(core.rsStatus?.hasAPIC == false)
                core.run(frames: 420)
                try core.saveState(to: pic)
                try core.setSetting("rs_apic", to: "true")
                #expect(core.rsStatus?.hasAPIC == false)
                core.reset()
                core.run(frames: 420)
                #expect(core.rsStatus?.hasAPIC == true)
                #expect(core.rsStatus?.processors == 1)
                #expect(try core.readMemory(address: 0xfbe00, count: 4) == Array("_MP_".utf8))
                try core.saveState(to: apic)
                try core.loadState(from: pic)
                #expect(core.rsStatus?.hasAPIC == false)
                try core.setSetting("rs_apic", to: "false")
                try core.setSetting("rs_cpus", to: "2")
                core.reset()
                #expect(core.rsStatus?.hasAPIC == true)
                try core.loadState(from: apic)
                #expect(core.rsStatus?.processors == 1 && core.rsStatus?.hasAPIC == true)
                try core.setSetting("rs_cpus", to: "1")
                core.reset()
                #expect(core.rsStatus?.hasAPIC == false)
                try core.setSetting("rs_apic", to: "true")
                try core.saveSettings()
            }
            let core = try EmulatorCore(configuration: library.configuration(for: .pc9821, rsBackend: .automatic))
            #expect(core.setting("rs_apic") == "true")
            #expect(core.rsStatus?.hasAPIC == true)
            let old = try #require(CoreCatalog(.pc9821).cpuPresets.firstIndex(of: "Intel Pentium III"))
            try core.applyCPUPreset(old)
            core.reset()
            #expect(core.rsStatus?.hasAPIC == false)
        }

        @Test func processorCountIsMachineLocalAndColdPlugged() throws {
            let ia32 = CoreKind.pc9821.api.pointee
            #expect(ia32.rs_processors(2) == NP2A_ERROR_STATE)
            #expect(EmulatorCore.settingInfo("rs_cpus", kind: .pc9801) == nil)
            guard EmulatorCore.hasFeature(.rs, kind: .pc9821) else {
                #expect(EmulatorCore.settingInfo("rs_cpus", kind: .pc9821) == nil)
                return
            }
            let info = try #require(EmulatorCore.settingInfo("rs_cpus", kind: .pc9821))
            #expect(info.choices == [1, 2, 4, 8])
            #expect(MachineSettings.takesEffectAtReset("rs_cpus"))
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let state = base.appending(path: "multiprocessor.np2s")
            do {
                let core = try EmulatorCore(configuration: library.configuration(for: .pc9821, rsBackend: .automatic))
                #expect(core.setting("rs_cpus") == "2")
                #expect(core.rsStatus?.processors == 2)
                try core.setSetting("rs_apic", to: "false")
                #expect(ia32.rs_processors(5) == NP2A_ERROR_INVALID_ARGUMENT)
                #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("rs_cpus", to: "3") }
                var prior = 2
                for count in [1, 2, 4, 8, 2, 1, 8] {
                    try core.setSetting("rs_cpus", to: String(count))
                    #expect(core.rsStatus?.requestedProcessors == count)
                    #expect(core.rsStatus?.processors == prior)
                    core.reset()
                    // Wait for the ITF at F8000h to switch to the BIOS ROM bank.
                    core.run(frames: 420)
                    let status = try #require(core.rsStatus)
                    #expect(status.processors == count)
                    #expect(status.onlineProcessors == 1)
                    #expect(status.slices == 0 && status.starts == 0)
                    let signature = try core.readMemory(address: 0xfbe00, count: 4)
                    #expect(signature == (count == 1 ? [0, 0, 0, 0] : Array("_MP_".utf8)))
                    prior = count
                }
                try core.saveState(to: state)
                #expect(ia32.rs_processors(4) == NP2A_OK)
                #expect(core.setting("rs_cpus") == "4")
                core.reset()
                try core.loadState(from: state)
                #expect(core.rsStatus?.processors == 8)
                #expect(core.rsStatus?.requestedProcessors == 4)
                core.reset()
                #expect(core.rsStatus?.processors == 4)
                try core.saveSettings()
            }
            do {
                let core = try EmulatorCore(configuration: library.configuration(for: .pc9801), kind: .pc9801)
                #expect(core.setting("rs_cpus") == nil)
                try core.saveSettings()
            }
            do {
                let core = try EmulatorCore(configuration: library.configuration(for: .pc9821, rsBackend: .portable))
                #expect(core.rsStatus?.processors == 4)
                let old = try #require(CoreCatalog(.pc9821).cpuPresets.firstIndex(of: "Intel Pentium III"))
                try core.applyCPUPreset(old)
                core.reset()
                #expect(core.rsStatus?.processors == 1)
                #expect(core.setting("rs_cpus") == "4")
            }
            try "[NP2A]\nrs_cpus=3\n".write(to: library.settingsFile, atomically: true, encoding: .utf8)
            let core = try EmulatorCore(configuration: library.configuration(for: .pc9821))
            #expect(core.rsStatus?.requestedProcessors == 1)
        }

        @Test func matchingFrameAndAudioHashes() throws {
            guard EmulatorCore.hasFeature(.rs, kind: .pc9821) else { return }
            func run(_ mode: RSBackend) throws -> [UInt64] {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                var config = EmulatorConfiguration(baseDirectory: base)
                config.deterministic = true
                config.rsBackend = mode
                let core = try EmulatorCore(configuration: config)
                var frames = [UInt64]()
                let samples = BootTests.run(core, frames: 32, frameHashes: &frames)
                return frames + [UInt64(samples.audio), samples.hash]
            }
            let reference = try run(.portable)
            #expect(try run(.automatic) == reference)
        }
    }
}
