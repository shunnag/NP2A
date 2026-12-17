//
// DualCoreTests.swift: the PC-9801 core beside the PC-9821 core.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Core
import Testing
@testable import NP2Kit

extension BootTests {
    /// The package links two builds of the core into one binary: NP2Core
    /// (IA-32, PC-9821), which EmulatorCore drives, and NP2Core98 (i286,
    /// PC-9801), whose symbols are hidden except the entry that returns its
    /// function table. Both are started at once here: each must keep its own
    /// state.
    @Suite struct DualCoreTests {
        static let ia32Message = "NP2A IA32 CORE OK"
        static let i286Message = "NP2A I286 CORE OK"
        /// BIOS work area 0401h: extended memory in 128 KB units, at most
        /// 15 MB. The i286 core's default is 13 MB (pccore.c), the IA-32
        /// core's 32 MB.
        static let extendedMemoryAddress: UInt32 = 0x401

        static func read(_ core: np2a_core_api, address: UInt32, count: Int) -> [UInt8]? {
            var bytes = [UInt8](repeating: 0, count: count)
            let result = bytes.withUnsafeMutableBytes { core.debug_read_memory(address, $0.baseAddress!, $0.count) }
            return result == NP2A_OK ? bytes : nil
        }

        @Test func i286CoreBootsBesideTheIA32Core() throws {
            let ia32Base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: ia32Base) }
            let i286Base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: i286Base) }
            let ia32Image = ia32Base.appending(path: "boot.hdm")
            let i286Image = i286Base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: ia32Image, message: Self.ia32Message)
            try TestDisks.writeBootFloppy(to: i286Image, message: Self.i286Message)

            let i286 = EmulatorCore.pc9801CoreTable
            #expect(String(cString: i286.variant) == "i286")
            #expect(i286.api_version == NP2A_API_VERSION)
            #expect(String(cString: np2a_core_ia32().pointee.variant) == "ia32")

            let core = try BootTests.makeCore(base: ia32Base)
            // The IA-32 core's np2a_initialize() does not reach the i286 core.
            #expect(np2a_is_initialized())
            #expect(!i286.is_initialized())

            var configuration = np2a_config()
            i286.config_init(&configuration)
            configuration.deterministic = true
            configuration.sample_rate = 44100
            let started = i286Base.withUnsafeFileSystemRepresentation { path -> np2a_result in
                guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
                configuration.base_dir = path
                configuration.rom_dir = path
                return i286.initialize(&configuration)
            }
            try #require(started == NP2A_OK)
            defer { i286.terminate() }
            #expect(i286.is_initialized())
            for feature in CoreFeature.allCases {
                #expect(i286.has_feature(feature.cValue) == EmulatorCore.hasFeature(feature))
            }

            // Without the IDE controller: two SASI/IDE units and no CD-ROM
            // drive.
            #expect(i286.cd_drive() == -1)
            #expect(core.cdDrive != nil)
            #expect(i286.hdd_set(NP2A_HDD_IDE0, nil) == NP2A_OK)
            #expect(i286.hdd_set(NP2A_HDD_IDE2, nil) == NP2A_ERROR_INVALID_ARGUMENT)
            #expect(i286.hdd_set(NP2A_HDD_IDE3, nil) == NP2A_ERROR_INVALID_ARGUMENT)
            #expect(i286.hdd_set(NP2A_HDD_SCSI0, nil) == NP2A_OK)

            try core.insertFloppy(drive: 0, url: ia32Image)
            let inserted = i286Image.withUnsafeFileSystemRepresentation { path -> np2a_result in
                guard let path else { return NP2A_ERROR_INVALID_ARGUMENT }
                return i286.fdd_insert(0, path, true)
            }
            #expect(inserted == NP2A_OK)

            // Frames of the two machines in turn.
            for _ in 0..<300 {
                core.runFrame()
                i286.run_frame()
            }
            #expect(core.frameCount == 300)
            #expect(i286.frame_count() == 300)

            // Each booted its own floppy.
            let ia32Text = try core.readMemory(address: TestDisks.messageAddress, count: Self.ia32Message.utf8.count * 2)
            #expect(TestDisks.text(fromTextVRAM: ia32Text) == Self.ia32Message)
            let i286Text = try #require(Self.read(i286, address: TestDisks.messageAddress, count: Self.i286Message.utf8.count * 2))
            #expect(TestDisks.text(fromTextVRAM: i286Text) == Self.i286Message)
            // And each is its own machine.
            let i286Memory = try #require(Self.read(i286, address: Self.extendedMemoryAddress, count: 1))
            let ia32Memory = try core.readMemory(address: Self.extendedMemoryAddress, count: 1)
            #expect(i286Memory == [13 * 8])
            #expect(ia32Memory != i286Memory)

            // Ending the i286 core leaves the IA-32 core running.
            i286.terminate()
            #expect(!i286.is_initialized())
            #expect(np2a_is_initialized())
            core.run(frames: 10)
            #expect(core.frameCount == 310)
            let after = try core.readMemory(address: TestDisks.messageAddress, count: Self.ia32Message.utf8.count * 2)
            #expect(TestDisks.text(fromTextVRAM: after) == Self.ia32Message)
        }
    }
}
