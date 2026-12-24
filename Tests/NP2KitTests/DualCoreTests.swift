//
// DualCoreTests.swift: the PC-9821 and PC-9801 cores in one process.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2CoreAPI
import Testing
@testable import NP2Kit

extension BootTests {
    /// The package links two builds of the core into one binary: NP2Core
    /// (IA-32, PC-9821) and NP2Core98 (i286, PC-9801). All their symbols but
    /// the entries that return their function tables are hidden, so each
    /// keeps its own state. EmulatorCore runs one of them at a time, chosen
    /// by its CoreKind.
    @Suite struct DualCoreTests {
        static func message(_ kind: CoreKind) -> String {
            kind == .pc9821 ? "NP2A IA32 CORE OK" : "NP2A I286 CORE OK"
        }

        /// BIOS work area 0401h: extended memory in 128 KB units, at most
        /// 15 MB. The i286 core's default is 13 MB (pccore.c), the IA-32
        /// core's 32 MB.
        static let extendedMemoryAddress: UInt32 = 0x401

        static func makeCore(_ kind: CoreKind, base: URL) throws -> EmulatorCore {
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            configuration.sampleRate = 44100
            return try EmulatorCore(configuration: configuration, kind: kind)
        }

        @Test func eachTableDescribesItsCore() {
            #expect(CoreKind.pc9821.api != CoreKind.pc9801.api)
            for kind in CoreKind.allCases {
                let api = kind.api.pointee
                #expect(api.api_version == NP2A_API_VERSION)
                #expect(EmulatorCore.apiVersion(kind: kind) == Int(NP2A_API_VERSION))
                #expect(String(cString: api.variant) == (kind == .pc9821 ? "ia32" : "i286"))
                #expect(api.core_kind_get() == (kind == .pc9821 ? NP2A_CORE_PC9821 : NP2A_CORE_PC9801))
                #expect(CoreKind(api: kind.api) == kind)
                #expect(!api.is_initialized())
                // One build: the same optional features and NP2kai version.
                #expect(EmulatorCore.hasFeature(.rs, kind: kind) == EmulatorCore.cpuPresets(kind: kind).contains("RS-CPU (IA-32)"))
                for feature in CoreFeature.allCases where feature != .rs {
                    #expect(EmulatorCore.hasFeature(feature, kind: kind) == EmulatorCore.hasFeature(feature, kind: .pc9821))
                }
                #expect(EmulatorCore.coreVersion(kind: kind) == EmulatorCore.coreVersion(kind: .pc9821))
                // CoreCatalog holds what the core's table says.
                let catalog = CoreCatalog(kind)
                #expect(catalog.keys == EmulatorCore.settingKeys(kind: kind))
                #expect(catalog.cpuPresets == EmulatorCore.cpuPresets(kind: kind))
                for key in catalog.keys {
                    #expect(catalog.info(key) == EmulatorCore.settingInfo(key, kind: kind), "\(key)")
                    #expect(catalog.defaultValue(key) == EmulatorCore.settingDefault(key, kind: kind), "\(key)")
                }
            }
            #expect(EmulatorCore.activeKind == nil)
            // The PC-9801 core's table has its own settings: fewer of them
            // (no IDE, PCI or large memory), all known to the PC-9821 core.
            let keys98 = EmulatorCore.settingKeys(kind: .pc9801)
            let keys21 = EmulatorCore.settingKeys(kind: .pc9821)
            #expect(!keys98.isEmpty)
            #expect(keys98.count < keys21.count)
            #expect(Set(keys98).isSubset(of: Set(keys21)))
            #expect(CoreCatalog.allKeys == keys21)
            #expect(EmulatorCore.settingInfo("HDD3FILE", kind: .pc9801) == nil)
            #expect(EmulatorCore.settingInfo("HDD3FILE", kind: .pc9821) != nil)
        }

        /// Each core in turn, twice: the one-core lock lets a core start
        /// once the other has ended, and each boots the generated floppy on
        /// its own machine.
        @Test func alternatingBoots() throws {
            for round in 1...2 {
                for kind in CoreKind.allCases {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let image = base.appending(path: "boot.hdm")
                    let message = Self.message(kind)
                    try TestDisks.writeBootFloppy(to: image, message: message)
                    do {
                        let core = try Self.makeCore(kind, base: base)
                        #expect(core.kind == kind)
                        #expect(EmulatorCore.activeKind == kind)
                        for other in CoreKind.allCases {
                            #expect(other.api.pointee.is_initialized() == (other == kind))
                        }
                        try core.insertFloppy(drive: 0, url: image)
                        core.run(frames: 300)
                        #expect(core.frameCount == 300)
                        let text = try core.readMemory(address: TestDisks.messageAddress, count: message.utf8.count * 2)
                        #expect(TestDisks.text(fromTextVRAM: text) == message, "round \(round), \(kind)")
                        let memory = try core.readMemory(address: Self.extendedMemoryAddress, count: 1)
                        switch kind {
                        case .pc9821:
                            #expect(memory != [13 * 8])
                            #expect(core.cdDrive != nil)
                        case .pc9801:
                            #expect(memory == [13 * 8])
                            // Without the IDE controller: two SASI/IDE units
                            // and no CD-ROM drive.
                            #expect(core.cdDrive == nil)
                            try core.setHardDisk(.ide(0), url: nil)
                            #expect(throws: EmulatorError.invalidArgument) { try core.setHardDisk(.ide(2), url: nil) }
                            #expect(throws: EmulatorError.invalidArgument) { try core.setHardDisk(.ide(3), url: nil) }
                            try core.setHardDisk(.scsi(0), url: nil)
                        }
                    }
                    // Ended: neither core is initialised, none is active.
                    #expect(EmulatorCore.activeKind == nil)
                    for other in CoreKind.allCases {
                        #expect(!other.api.pointee.is_initialized())
                    }
                }
            }
        }

        /// While a core exists, starting another one, of either kind, is
        /// refused, and the refusal leaves the running core alone. A start
        /// that fails takes no lock and sets no active core: the same kind
        /// starts afterwards.
        @Test func secondCoreIsRefused() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            do {
                let core = try Self.makeCore(.pc9821, base: base)
                core.run(frames: 5)
                for kind in CoreKind.allCases {
                    #expect(throws: EmulatorError.invalidState) { _ = try Self.makeCore(kind, base: base) }
                }
                #expect(EmulatorCore.activeKind == .pc9821)
                #expect(CoreKind.pc9821.api.pointee.is_initialized())
                #expect(!CoreKind.pc9801.api.pointee.is_initialized())
                core.run(frames: 5)
                #expect(core.frameCount == 10)
            }
            let missing = base.appending(path: "missing", directoryHint: .isDirectory)
            for kind in CoreKind.allCases {
                #expect(throws: EmulatorError.io) { _ = try Self.makeCore(kind, base: missing) }
                #expect(EmulatorCore.activeKind == nil)
                #expect(!kind.api.pointee.is_initialized())
                let core = try Self.makeCore(kind, base: base)
                #expect(EmulatorCore.activeKind == kind)
                core.run(frames: 5)
                #expect(core.frameCount == 5)
            }
            #expect(EmulatorCore.activeKind == nil)
        }

        /// The instance-less input and audio calls reach the core that runs,
        /// here the PC-9801 one.
        @Test func staticCallsReachThePC9801Core() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.makeCore(.pc9801, base: base)
            #expect(EmulatorCore.activeKind == .pc9801)
            core.run(frames: 2)

            // A key: with XSHIFT 1 the right SHIFT latches, and the static
            // keyboardLocks reads the latch back.
            try core.setSetting("XSHIFT", to: "1")
            #expect(EmulatorCore.keyboardLocks.isEmpty)
            EmulatorCore.keyDown(PC98Key.rightShift)
            EmulatorCore.keyUp(PC98Key.rightShift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks == [.shift])
            #expect(core.api.pointee.keyboard_locks() == UInt32(NP2A_LOCK_SHIFT))
            EmulatorCore.keyDown(PC98Key.rightShift)
            EmulatorCore.keyUp(PC98Key.rightShift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks.isEmpty)

            // Audio: the static calls read the PC-9801 core's queue.
            core.run(frames: 60)
            let available = EmulatorCore.audioAvailable
            #expect(available > 0)
            #expect(available == core.api.pointee.audio_available())
            #expect(EmulatorCore.audioCapacity == core.api.pointee.audio_capacity())
            var buffer = [Int16](repeating: 0x7fff, count: 1024 * 2)
            let got = buffer.withUnsafeMutableBufferPointer {
                EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 1024)
            }
            #expect(got == min(1024, available))
            #expect(EmulatorCore.audioAvailable == available - got)
        }

        /// [D6] A saved state of the other machine type is refused, in both
        /// directions, before anything is read into the machine
        /// (MachineTypeMismatch); the core's own check (statsave_check)
        /// refuses it as well when called directly. The machine runs on as it
        /// was and the file is left as it is.
        @Test(arguments: [(CoreKind.pc9821, CoreKind.pc9801), (.pc9801, .pc9821)])
        func stateOfTheOtherMachineTypeIsRefused(saved: CoreKind, loading: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: image, message: Self.message(saved))
            let state = base.appending(path: "other.np2s")
            do {
                let core = try Self.makeCore(saved, base: base)
                try core.insertFloppy(drive: 0, url: image)
                core.run(frames: 300)
                try core.saveState(to: state)
            }
            #expect(EmulatorCore.machineType(ofStateAt: state) == saved)
            let kept = try Data(contentsOf: state)

            let core = try Self.makeCore(loading, base: base)
            core.run(frames: 30)
            func snapshot() throws -> [UInt8] {
                try core.readMemory(address: 0xA0000, count: 0x2000) + core.readMemory(address: 0x400, count: 0x200)
            }
            let before = try snapshot()
            #expect(throws: MachineTypeMismatch(expected: loading, found: saved)) { try core.loadState(from: state) }
            #expect(try snapshot() == before)
            #expect(core.frameCount == 30)
            let result = state.withUnsafeFileSystemRepresentation { core.api.pointee.state_load($0!) }
            #expect(result == NP2A_ERROR_FAILED)
            #expect(try snapshot() == before)
            #expect(core.frameCount == 30)
            #expect(core.pollMessage() == nil)
            core.run(frames: 5)
            #expect(core.frameCount == 35)
            #expect(try Data(contentsOf: state) == kept)

            // Its own machine type takes it.
            let own = state.deletingLastPathComponent().appending(path: "own.np2s")
            try core.saveState(to: own)
            #expect(EmulatorCore.machineType(ofStateAt: own) == loading)
            try core.loadState(from: own)
        }

        /// machineType(ofStateAt:) places only complete states: a missing
        /// file, other data, a bare header or a state cut short is nobody's,
        /// and goes to the core, which refuses what is not a state without
        /// touching the machine.
        @Test(arguments: CoreKind.allCases) func undecidedStateFiles(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.makeCore(kind, base: base)
            core.run(frames: 30)
            let state = base.appending(path: "state.np2s")
            try core.saveState(to: state)
            let data = try Data(contentsOf: state)
            #expect(EmulatorCore.machineType(ofStateAt: state) == kind)
            #expect(EmulatorCore.machineType(ofStateAt: base.appending(path: "missing.np2s")) == nil)
            let cases: [(String, Data)] = [
                ("text", Data("not a state".utf8)),
                ("header", data.prefix(48)),
                ("half", data.prefix(data.count / 2)),
                ("all but the end", data.dropLast(8)),
            ]
            for (name, bytes) in cases {
                let url = base.appending(path: "\(name).np2s")
                try bytes.write(to: url)
                #expect(EmulatorCore.machineType(ofStateAt: url) == nil, "\(name)")
            }
            let before = try core.readMemory(address: 0xA0000, count: 0x2000)
            #expect(throws: EmulatorError.failed) { try core.loadState(from: base.appending(path: "text.np2s")) }
            #expect(try core.readMemory(address: 0xA0000, count: 0x2000) == before)
            #expect(core.frameCount == 30)
        }

        /// The PC-9801 machine's hard disk slots (two SASI units and SCSI
        /// IDs 0-3) take new images of each format NP2A creates as the
        /// PC-9821 machine's IDE and SCSI slots do: a reset opens an image
        /// without a message, or does not open it and says so.
        @Test func hardDisksMountAsInThePC9821Machine() throws {
            var opened: [CoreKind: [String]] = [:]
            for kind in CoreKind.allCases {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let core = try Self.makeCore(kind, base: base)
                core.run(frames: 2)
                while core.pollMessage() != nil {}
                for (name, slot) in [("first", DiskSlot.ide(0)), ("second", .ide(1)), ("scsi0", .scsi(0)), ("scsi3", .scsi(3))] {
                    if kind == .pc9821 && slot == .ide(1) { continue }    // the CD-ROM drive
                    #expect(CoreCatalog(kind).hardDiskSlots.contains(slot))
                    for format in NewHardDiskFormat.allCases {
                        let url = base.appending(path: "\(name).\(format.fileExtension)")
                        try EmulatorCore.createHardDisk(at: url, format: format, sizeMB: 5)
                        try core.setHardDisk(slot, url: url)
                        core.reset()
                        core.run(frames: 2)
                        var messages: [EmulatorMessage] = []
                        while let message = core.pollMessage() { messages.append(message) }
                        let inUse = try core.imagesInUse().contains { URL(fileURLWithPath: $0.path).lastPathComponent == url.lastPathComponent }
                        #expect(messages.isEmpty == inUse, "\(kind) \(name) \(format): \(messages)")
                        if inUse { opened[kind, default: []].append("\(name == "second" ? "first" : name) \(format)") }
                        try core.setHardDisk(slot, url: nil)
                        try FileManager.default.removeItem(at: url)
                    }
                }
            }
            let pc9801 = Set(opened[.pc9801] ?? [])
            #expect(pc9801 == Set(opened[.pc9821] ?? []), "PC-9801: \(opened[.pc9801] ?? []), PC-9821: \(opened[.pc9821] ?? [])")
            #expect(pc9801.contains("first nhd") && pc9801.contains("first hdi") && pc9801.contains("scsi0 nhd") && pc9801.contains("scsi0 hdi"), "\(pc9801)")
        }

        /// With no core running, the instance-less input and audio calls do
        /// nothing: no input, no audio, silence in the buffer.
        @Test func staticCallsWithoutACoreDoNothing() throws {
            #expect(EmulatorCore.activeKind == nil)
            EmulatorCore.keyDown(PC98Key.rightShift)
            EmulatorCore.keyUp(PC98Key.rightShift)
            EmulatorCore.releaseAllKeys()
            EmulatorCore.mouseMove(dx: 3, dy: 4)
            EmulatorCore.mouseButtons(left: true, right: false)
            EmulatorCore.setJoystick(connected: true, buttons: [.up])
            #expect(EmulatorCore.keyboardLocks.isEmpty)
            #expect(EmulatorCore.audioAvailable == 0)
            #expect(EmulatorCore.audioCapacity == 0)
            var buffer = [Int16](repeating: 0x7fff, count: 64 * 2)
            let got = buffer.withUnsafeMutableBufferPointer {
                EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 64)
            }
            #expect(got == 0)
            #expect(buffer.allSatisfy { $0 == 0 })
            // Disk images need no running core.
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let url = base.appending(path: "blank.hdm")
            try EmulatorCore.createFloppy(at: url, format: .raw2HD)
            let size = try #require(try url.resourceValues(forKeys: [.fileSizeKey]).fileSize)
            #expect(size == TestDisks.raw2HDSize)
            #expect(EmulatorCore.activeKind == nil)
        }
    }
}
