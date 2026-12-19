//
// FloppyBootTests.swift: boots a generated floppy (regression test).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    /// Boots TestDisks.bootFloppy: an original boot sector that writes a
    /// message into text VRAM. Checks the message in memory, that the screen
    /// differs from the no-disk screen and that it is stable afterwards.
    @Suite struct FloppyBootTests {
        static func screenHash(_ core: EmulatorCore) throws -> UInt64 {
            try core.withFramebuffer { $0.contentHash() }
        }

        @Test func v30BootAndRestore() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "v30.hdm")
            let state = base.appending(path: "v30.np2s")
            try TestDisks.writeBootFloppy(to: image)
            let core = try BootTests.makeCore(base: base, kind: .pc9801)
            var settings = MachineSettings(kind: .pc9801)
            settings.selectsV30 = true
            try core.setSetting("DIPswtch", to: #require(settings.values["DIPswtch"]))
            core.reset()
            try core.insertFloppy(drive: 0, url: image, readOnly: true)
            _ = ScriptedBootTests.run(core, frames: 400, keys: try KeyScript("340:v,352:3,364:0"))
            // Low bits of MEMB_SYS_TYPE: 0 V30, 1 80286, 3 80386 or newer.
            // The BIOS also sets the IDE flag in this byte.
            let system = try core.readMemory(address: 0x480, count: 1)[0]
            #expect(system & 3 == 0)
            #expect(TestDisks.text(fromTextVRAM: try core.readMemory(address: TestDisks.echoAddress, count: 10)) == "v30")
            try core.saveState(to: state)
            core.reset()
            try core.loadState(from: state)
            core.keyDown(0x1d)
            core.run(frames: 4)
            core.keyUp(0x1d)
            core.run(frames: 6)
            #expect(TestDisks.text(fromTextVRAM: try core.readMemory(address: TestDisks.echoAddress, count: 10)) == "v30a")
            #expect(core.floppyState(drive: 0).isReadOnly)
        }

        /// The BIOS reads the same 1024-byte boot record into 1FC0:0000
        /// from an HD as from a floppy. Use only the generated test program.
        @Test(arguments: CoreKind.allCases, NewHardDiskFormat.allCases)
        func bootsNewHardDisk(kind: CoreKind, format: NewHardDiskFormat) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "boot.\(format.fileExtension)")
            try EmulatorCore.createHardDisk(at: disk, format: format, sizeMB: 5)
            let header: UInt64 = switch format {
            case .hdi: 4096
            case .nhd: 512
            case .thd: 256
            case .vhd: 220
            }
            let file = try FileHandle(forUpdating: disk)
            try file.seek(toOffset: header)
            let boot = try file.read(upToCount: 1024)
            #expect(boot?.count == 1024)
            try file.seek(toOffset: header)
            try file.write(contentsOf: TestDisks.bootFloppy().prefix(1024))
            try file.close()
            let core = try BootTests.makeCore(base: base, kind: kind)
            let scsi = format == .vhd
            try core.setHardDisk(scsi ? .scsi(0) : .ide(0), url: disk)
            core.reset()
            #expect(core.debugUnitConnected(scsi ? 0x20 : 0))
            core.run(frames: 400)
            #expect(try core.readMemory(address: 0x584, count: 1) == [scsi ? 0xa0 : 0x80])
            let text = TestDisks.text(fromTextVRAM: try core.readMemory(address: TestDisks.messageAddress, count: 64))
            #expect(text == TestDisks.defaultMessage)
        }

        @Test(arguments: CoreKind.allCases) func bootsGeneratedFloppy(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }

            // Reference: the screen without a disk.
            var core: EmulatorCore? = try BootTests.makeCore(base: base, kind: kind)
            core!.run(frames: 300)
            let noDiskHash = try Self.screenHash(core!)
            core = nil

            let image = base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: image)
            core = try BootTests.makeCore(base: base, kind: kind)
            let booted = core!
            // Inserted before the first frame: ready at once.
            try booted.insertFloppy(drive: 0, url: image)
            booted.run(frames: 300)

            let message = TestDisks.defaultMessage
            let memory = try booted.readMemory(address: TestDisks.messageAddress, count: message.utf8.count * 2)
            let codes = stride(from: 0, to: memory.count, by: 2).map { memory[$0] }
            #expect(String(decoding: codes, as: UTF8.self) == message)

            let bootedHash = try Self.screenHash(booted)
            #expect(bootedHash != noDiskHash)
            booted.run(frames: 30)
            #expect(try Self.screenHash(booted) == bootedHash, "the booted screen should be stable")
        }
    }
}
