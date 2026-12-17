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
