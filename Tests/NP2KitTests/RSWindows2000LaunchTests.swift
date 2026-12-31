// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

#if os(macOS)
import AVFAudio
import Foundation
import NP2AudioRender
import Testing
@testable import NP2Kit

extension BootTests {
    @MainActor
    @Suite struct RSWindows2000LaunchTests {
        typealias Launch = RSWindows2000Launch

        private func launch(_ args: [String]) throws -> Launch {
            guard case .windows2000(let plan) = try Launch.parse(args) else { throw Launch.Failure.configuration }
            return plan
        }

        private func hdi(_ fields: [UInt32] = [0, 0, 4096, 16384, 512, 8, 2, 2]) -> Data {
            var data = fields.map { $0.littleEndian }.withUnsafeBytes { Data($0) }
            data.count = 4096 + 16384
            return data
        }

        private func nhd(header: UInt32 = 512, cylinders: UInt32 = 2, heads: UInt16 = 2,
                         sectors: UInt16 = 8, bytes: UInt16 = 512) -> Data {
            var data = Data("T98HDDIMAGE.R0\0".utf8)
            data.count = 0x110
            data.append([header, cylinders].map(\.littleEndian).withUnsafeBytes { Data($0) })
            data.append([heads, sectors, bytes].map(\.littleEndian).withUnsafeBytes { Data($0) })
            data.count = 512 + 16384
            return data
        }

        @Test func nhdGeometryAndSignature() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "試験 2.NhD")
            var wrongSignature = nhd()
            wrongSignature[14] = 1
            for bytes in [hdi(), wrongSignature, Data(nhd().prefix(511)), Data(nhd().dropLast()),
                          nhd(header: 511), nhd(header: 513), nhd(cylinders: 0), nhd(cylinders: 65536),
                          nhd(heads: 0), nhd(heads: 256), nhd(sectors: 0), nhd(sectors: 256),
                          nhd(bytes: 128), nhd(bytes: 1024), nhd(header: .max, cylinders: .max,
                                                            heads: .max, sectors: .max, bytes: .max)] {
                try bytes.write(to: disk)
                #expect(throws: Launch.Failure.invalidDisk) { try RSBootDiskLock(disk) }
                #expect(try Data(contentsOf: disk) == bytes)
            }
            var extended = nhd(header: 4096)
            extended.count += 4096 - 512
            for bytes in [nhd(), extended, nhd(sectors: 16, bytes: 256), nhd(sectors: 4, bytes: 1024)] {
                try bytes.write(to: disk)
                let lock = try RSBootDiskLock(disk)
                #expect(throws: Launch.Failure.busy) { try RSBootDiskLock(disk) }
                try lock.verifyIdentity()
                #expect(try Data(contentsOf: disk) == bytes)
            }
        }

        @Test func ordinaryLaunchAndErrors() throws {
            guard case .app = try Launch.parse([]),
                  case .app = try Launch.parse(["-psn_0_12345"]),
                  case .app = try Launch.parse(["-NP2ADockIcon", "Neko98-RA2"]),
                  case .help = try Launch.parse(["--help"]),
                  case .help = try Launch.parse(["-AppleLanguages", "(ja)", "--help"]),
                  case .version = try Launch.parse(["--version", "-psn_0_12345"]),
                  case .help = try Launch.parse(["-h"]),
                  case .version = try Launch.parse(["--version"]) else {
                Issue.record("Unexpected startup mode")
                return
            }
            let ok = ["--windows-2000", "/guest.hdi"]
            for bad in [["--check"], ["--typo"], ["guest.hdi"], ["-windows-2000", "/guest.hdi"],
                        ["--windows-2000"], ["--windows-2000", ""],
                        ["guest.nhd"], ["-windows-2000", "/guest.NHD"], ["--windows-2000", "test.nhd"],
                        ["--windows-2000", "--check"], ["--windows-2000", "/image.iso"],
                        ["--windows-2000", "guest.hdi"], ["--windows-2000", "~/guest.hdi"],
                        ["--windows-2000", "disk\0.hdi"], ok + ok, ok + ["--check", "--check"],
                        ok + ["--cpus"], ok + ["--cpus", "0"], ok + ["--cpus", "3"],
                        ok + ["--cpus", "4"], ok + ["--cpus", "01"], ok + ["--cpus", "-1"],
                        ok + ["--cpus", "1", "--cpus", "2"],
                        ok + ["--cpu-multiplier", "0"], ok + ["--cpu-multiplier", "1748"],
                        ok + ["--cpu-multiplier", "1.5"], ok + ["--cpu-multiplier", "-8"],
                        ok + ["--memory-mb", "0"], ok + ["--memory-mb", "+32"],
                        ok + ["--memory-mb", "064"], ok + ["--memory-mb", "4001"],
                        ok + ["--memory-mb", "4294967296"],
                        ok + ["--cpu-multiplier", "2", "--cpu-multiplier", "32"],
                        ok + ["--memory-mb", "64", "--memory-mb", "256"],
                        ok + ["--display", "rs-gpu", "--pci", "--voodoo2", "1"],
                        ok + ["--voodoo2", "2", "--pci", "--display", "rs-gpu"],
                        ok + ["--voodoo2", "1"], ok + ["--pci", "--voodoo2", "3"],
                        ok + ["--pci", "--voodoo2", "01"], ok + ["--voodoo2", "SLI", "--pci"],
                        ok + ["--voodoo2", "1", "--pci", "--voodoo2", "2"],
                        ok + ["--pci", "--pci"], ok + ["--display"], ok + ["--audio", "midi"],
                        ok + ["--display", "vga"], ok + ["--selftest"], ok + ["--help"],
                        ok + ["-h"], ok + ["--version"], ["-AppleLocale", "--version", "--help"],
                        ok + ["--rsmouse", "--no-seamless"], ok + ["--rsmouse", "--rsmouse"],
                        ok + ["--fast-start", "guest.hdi"]] {
                #expect(throws: Launch.Failure.self) { try Launch.parse(bad) }
            }
        }

        @Test func singleProcessorKeepsTheWindowsAPIC() throws {
            guard CoreCatalog(.pc9821).hasFeature(.rs) else { return }
            let args = ["--windows-2000", "/Single CPU.hdi", "--display", "rs-gpu", "--pci"]
            let preset = try launch(args)
            let single = try launch(args + ["--cpus", "1"])
            #expect(single.summary.contains("CPUs=1 APIC=on"))
            #expect(single.settings[bool: "rs_apic"])
            #expect(single.settings[number: "rs_cpus"] == 1)
            #expect(single.settings.changes(from: preset.settings).map(\.key) == ["rs_cpus"])
            #expect(try launch(args + ["--cpus", "2"]).settings == preset.settings)
            var resources = Launch.Resources()
            try resources.set("--cpus", to: "1")
            #expect(!resources.isEmpty)
            #expect(try resources.applying(to: preset.settings) == single.settings)
            #expect(throws: Launch.Failure.syntax("--cpus")) { try resources.set("--cpus", to: "2") }
            var noAPIC = preset.settings
            noAPIC[bool: "rs_apic"] = false
            #expect(throws: Launch.Failure.configuration) { try resources.applying(to: noAPIC) }
            #expect(try launch(args).settings == preset.settings)
        }

        @Test func playbackResourcesMatchOneShotLaunch() throws {
            guard CoreCatalog(.pc9821).hasFeature(.rs) else { return }
            let args = ["--windows-2000", "/Local Test.hdi", "--display", "npdisp", "--pci", "--voodoo2", "2"]
            let preset = try launch(args).settings
            var sizes = Launch.Resources()
            #expect(sizes.isEmpty)
            #expect(try sizes.applying(to: preset) == preset)
            try sizes.set("--memory-mb", to: "256")
            try sizes.set("--cpu-multiplier", to: "768")
            #expect(!sizes.isEmpty)
            let viaCLI = try launch(args + ["--cpu-multiplier", "768", "--memory-mb", "256"])
            #expect(try sizes.applying(to: preset) == viaCLI.settings)
            #expect(throws: Launch.Failure.syntax("--memory-mb")) { try sizes.set("--memory-mb", to: "64") }
            #expect(throws: Launch.Failure.syntax("--cpu-multiplier")) { try sizes.set("--cpu-multiplier", to: "32") }
            #expect(try sizes.applying(to: preset) == viaCLI.settings)
            #expect(preset.multiplier == 32 && preset.memoryMB == 64)
        }

        @Test func plannedHardwareAndIsolation() throws {
            let args = ["--windows-2000", "/日本語 のテスト.HDI"]
            guard CoreCatalog(.pc9821).hasFeature(.rs) else {
                #expect(throws: Launch.Failure.unsupported) { try launch(args) }
                return
            }
            let plan = try launch(args)
            #expect(plan.image.path == args[1])
            #expect(plan.settings == CoreCatalog(.pc9821).appDefaults)
            #expect(plan.settings[number: "rs_v2"] == 0)
            for pci in [[], ["--pci"]] {
                let gpu = try launch(args + pci + ["--display", "rs-gpu"])
                let plain = try launch(args + pci + ["--display", "npdisp", "--voodoo2", "0"])
                #expect(gpu.settings == plain.settings)
                #expect(gpu.display == .rsGPU && !gpu.settings.rsUsesPCI3D)
                #expect(gpu.summary.contains("display=rs-gpu"))
                #expect(gpu.pci == !pci.isEmpty)
                var saved = gpu.settings
                saved[number: "rs_v2"] = 1
                #expect(saved.rsUsesPCI3D == !pci.isEmpty)
            }
            let expanded = try launch(args + ["--cpu-multiplier", "768", "--memory-mb", "256",
                                              "--pci", "--display", "npdisp", "--voodoo2", "2"])
            #expect(expanded.settings.multiplier == 768 && expanded.settings.effectiveMultiplier == 768)
            #expect(expanded.settings.memoryMB == 256 && expanded.settings[number: "rs_v2"] == 2)
            #expect(expanded.summary.contains("RAM=256MB multiplier=768"))
            let maximum = try launch(args + ["--memory-mb", "4000", "--cpu-multiplier", "1747"])
            #expect(maximum.settings.memoryMB == 4000 && maximum.settings.effectiveMultiplier == 1747)
            #expect(try launch(args).settings == plan.settings)
            for count in 0...2 {
                let other = try launch(args + ["--voodoo2", String(count), "--pci", "--display", "npdisp"])
                #expect(other.pci && other.settings[bool: "USE98PCI"])
                #expect(other.settings[number: "rs_v2"] == count)
                #expect(other.settings.rsUsesPCI3D == (count > 0))
                #expect(other.settings.rsWindowAccelerator == .npdisp)
                #expect(other.summary.contains("voodoo2=\(count)"))
            }
            let empty = EmulatorLibrary(baseDirectory: FileManager.default.temporaryDirectory.appending(path: UUID().uuidString))
            #expect(plan.configuration.initialSettings == empty.configuration(for: .pc9821, rsBackend: .automatic).initialSettings)
            #expect(plan.audioBuffer == .standard)
            #expect(plan.audioBuffer.seconds == AudioOutput.Options().targetLatency)
            for choice in Launch.AudioBuffer.allCases {
                let other = try launch(args + ["--audio-buffer-ms", String(choice.rawValue)])
                #expect(other.audioBuffer == choice)
                #expect(other.settings.values == plan.settings.values)
                #expect(other.summary.contains("audio-buffer-ms=\(choice.rawValue)"))
            }
            #expect(!plan.pci && !plan.fastStart && !plan.checkOnly && plan.seamless)
            #expect(!plan.mouseWheel)
            let wheel = try launch(args + ["--rsmouse"])
            #expect(wheel.mouseWheel && wheel.seamless && wheel.settings.values == plan.settings.values)
            #expect(wheel.summary.contains("rsmouse=on"))
            #expect(plan.settings[bool: "rs_apic"] && plan.settings[number: "rs_cpus"] == 2)
            #expect(!plan.settings[bool: "USE98PCI"])
            #expect(plan.settings[bool: "IDE_BIOS"] && plan.settings[bool: "AIDEBIOS"])
            #expect(plan.settings[bool: "USE_CLGD"] && plan.settings[number: "CLGDTYPE"] == 0x5b)
            #expect(!plan.settings[bool: "rs_clip"] && !plan.settings[bool: "use_hdrv"] && !plan.settings[bool: "usehdrvn"])
            #expect(plan.settings.soundBoardID == 4)
            #expect(plan.settings.memoryMB == 64 && plan.settings.multiplier == 32)
            #expect(plan.settings.ideTypes == [.hardDisk, .cdrom, .none, .none])
            #expect(!plan.configuration.loadSettings && !plan.configuration.saveSettings)
            #expect(plan.library != .standard())
            #expect(plan.library == (try launch(args)).library)
            let other = try launch(["--pci", "--check", "--fast-start", "--no-seamless", "--audio", "off",
                                    "--windows-2000", "/another.hdi", "--display", "npdisp"])
            #expect(other.settings[bool: "USE98PCI"] && other.fastStart && !other.seamless && other.checkOnly)
            #expect(other.settings.soundBoardID == 0 && other.settings.rsWindowAccelerator == .npdisp)
            #expect(!other.settings[bool: "USEMPU98"] && !other.settings[bool: "USE_SMPU"])
            #expect(other.library != plan.library)
        }

        @Test func invalidOutputBuffers() {
            let args = ["--windows-2000", "/disk.nhd", "--audio-buffer-ms"]
            for rest in [[], ["0"], ["-1"], ["050"], ["+80"], ["80.0"], ["100ms"], ["150"],
                         ["999999999999999999999999"], ["50", "--audio-buffer-ms", "80"]] {
                #expect(throws: Launch.Failure.syntax("--audio-buffer-ms")) { try Launch.parse(args + rest) }
            }
        }

        /// Let the actual source render ten 256-frame requests without a refill.
        /// At 44.1 kHz this covers one video period followed by a 41 ms stall.
        /// Use no physical audio device and never depend on wall-clock sleeps.
        @Test(arguments: Launch.AudioBuffer.allCases)
        func outputAcrossProducerDelay(buffer: Launch.AudioBuffer) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let rate = 44_100
            let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: UInt32(rate)),
                                        kind: .pc9821)
            let target = AudioOutput(sampleRate: rate, options: .init(targetLatency: buffer.seconds)).targetQueuedFrames
            #expect(target == rate * buffer.rawValue / 1_000)
            let format = try #require(AVAudioFormat(standardFormatWithSampleRate: Double(rate), channels: 2))
            let engine = AVAudioEngine()
            let node = NP2AMakeAudioSourceNode(format)
            engine.attach(node)
            try engine.connectNode(node, to: engine.mainMixerNode, format: format)
            try engine.enableManualRenderingMode(.offline, format: format, maximumFrameCount: 256)
            let output = try #require(AVAudioPCMBuffer(pcmFormat: format, frameCapacity: 256))
            try engine.start()
            defer {
                engine.stop()
                NP2AAudioRenderSetLatencyLimit(6615, 2205)
                NP2AAudioRenderResetStats()
            }
            AudioRateTests.drain()
            core.run(frames: 12)
            let excess = EmulatorCore.audioAvailable - target
            try #require(excess > 0)
            var data = [Int16](repeating: 0, count: 2 * excess)
            _ = data.withUnsafeMutableBufferPointer { EmulatorCore.pullAudio(into: $0.baseAddress!, frames: excess) }
            try #require(EmulatorCore.audioAvailable == target)
            NP2AAudioRenderResetStats()
            NP2AAudioRenderSetLatencyLimit(6615, UInt32(target))
            for _ in 0..<10 {
                let status = try engine.renderOffline(256, to: output)
                try #require(status == .success)
            }
            let stats = NP2AAudioRenderGetStats()
            #expect(stats.renderedFrames == 2560)
            #expect(stats.pulledFrames == UInt64(min(2560, target)))
            #expect(stats.underruns == (buffer == .standard ? 2 : 0))
            #expect(stats.underrunFrames == UInt64(max(0, 2560 - target)))
            #expect(stats.droppedFrames == 0)
            #expect(EmulatorCore.audioAvailable == max(0, target - 2560))
        }

        @Test func lockValidationAndReplacement() throws {
            let fm = FileManager.default
            let base = try BootTests.makeBaseDirectory()
            defer { try? fm.removeItem(at: base) }
            let disk = base.appending(path: "試験 1.hdi")
            let alias = base.appending(path: "alias.hdi")
            #expect(throws: Launch.Failure.missing) { try RSBootDiskLock(disk) }
            try fm.createDirectory(at: alias, withIntermediateDirectories: false)
            #expect(throws: Launch.Failure.invalidDisk) { try RSBootDiskLock(alias) }
            try fm.removeItem(at: alias)
            for bytes in [Data(), Data(hdi().dropLast()), hdi([0,0,31,0,512,1,1,1]),
                          hdi([0,0,4096,0,128,2,2,1]), hdi([0,0,4096,0,512,0,1,1]),
                          hdi([0,0,4096,0,512,8,0,2]), hdi([0,0,4096,0,512,8,2,0]),
                          hdi([0,0,.max,1,.max,.max,.max,.max])] {
                try bytes.write(to: disk)
                #expect(throws: Launch.Failure.invalidDisk) { try RSBootDiskLock(disk) }
                #expect(try Data(contentsOf: disk) == bytes)
            }
            try hdi().write(to: disk)
            try fm.linkItem(at: disk, to: alias)
            do {
                let lock = try RSBootDiskLock(disk)
                #expect(throws: Launch.Failure.busy) { try RSBootDiskLock(alias) }
                try lock.verifyIdentity()
                try hdi().write(to: disk, options: .atomic)
                #expect(throws: Launch.Failure.changed) { try lock.verifyIdentity() }
            }
            try RSBootDiskLock(alias).verifyIdentity()
            #expect(try Data(contentsOf: alias) == hdi())
            let lock = try RSBootDiskLock(disk)
            try hdi().dropLast().write(to: disk)
            #expect(throws: Launch.Failure.changed) { try lock.verifyIdentity() }
        }

        @Test func coreAcceptsHardwareBeforeFirstFrame() async throws {
            let catalog = CoreCatalog(.pc9821)
            guard catalog.hasFeature(.rs) else { return }
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let ini = base.appending(path: "np2a.ini")
            let previous = Data("[NP2A]\nrs_cpus=8\nHDD1FILE=untouched.hdi\n".utf8)
            try previous.write(to: ini)
            var choices = [[], ["--display", "npdisp", "--audio", "wss", "--pci"], ["--display", "off", "--audio", "off"]]
            choices.append(["--cpus", "1", "--display", "rs-gpu", "--pci", "--audio", "wss", "--memory-mb", "256"])
            if catalog.hasFeature(.soundBlaster16) { choices.append(["--audio", "sb16"]) }
            if catalog.has("rs_v2") {
                choices.append(["--display", "npdisp", "--pci", "--voodoo2", "2",
                                "--cpu-multiplier", "768", "--memory-mb", "256"])
            }
            let cases = Launch.DiskFormat.allCases.flatMap { format in choices.map { (format, $0) } }
            for (index, entry) in cases.enumerated() {
                let (format, choice) = entry
                let image = base.appending(path: "テスト \(index).\(format.rawValue.uppercased())")
                try EmulatorCore.createHardDisk(at: image, format: format == .hdi ? .hdi : .nhd, sizeMB: 5)
                let original = try Data(contentsOf: image)
                let plan = try launch(["--windows-2000", image.path] + choice)
                #expect(plan.format == format)
                #expect(plan.summary.contains("IDE0=\(format.rawValue.uppercased())"))
                var configuration = plan.configuration
                configuration.baseDirectory = base
                configuration.romDirectory = base
                let disk = try RSBootDiskLock(plan.image)
                let session = EmulatorSession()
                try await session.start(configuration: configuration, kind: .pc9821, audio: nil, paused: true)
                do {
                    try await plan.attach(to: session, holding: disk)
                    let status = try await session.perform { $0.rsStatus }
                    #expect(status?.processors == (choice.contains("--cpus") ? 1 : 2))
                    #expect(status?.hasAPIC == true)
                    #expect(try await session.perform { $0.frameCount } == 0)
                    #expect(try await session.hardDiskPath(.ide(0)) == plan.image.path)
                } catch {
                    let keys = try await session.perform { core in
                        let values = Dictionary(uniqueKeysWithValues: catalog.machineSettingsKeys.compactMap { key in
                            core.setting(key).map { (key, $0) }
                        })
                        return plan.settings.changes(from: MachineSettings(values: values, kind: .pc9821)).map(\.key)
                    }
                    Issue.record("Startup failed for \(choice). Mismatched keys \(keys). \(error)")
                }
                await session.stop()
                #expect(try Data(contentsOf: ini) == previous)
                #expect(try Data(contentsOf: image) == original)
            }
        }
    }
}
#endif
