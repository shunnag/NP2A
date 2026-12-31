//
// ExternalROMTests.swift: check mapping at reset before executing any ROM.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct ExternalROMTests {
        @Test(arguments: CoreKind.allCases)
        func romNamesFromOtherSystems(kind: CoreKind) throws {
            // Use a dedicated directory on a case-sensitive test volume when supplied.
            let folder = ProcessInfo.processInfo.environment["NP2A_TEST_ROM_ROOT"]
            let root = folder.map { URL(fileURLWithPath: $0, isDirectory: true) } ?? .temporaryDirectory
            let base = root.appending(path: "np2a-rom-\(UUID().uuidString)", directoryHint: .isDirectory)
            try FileManager.default.createDirectory(at: base, withIntermediateDirectories: false)
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let directory = library.romsDirectory
            let bios = directory.appending(path: "bios.rom")
            let upper = directory.appending(path: "BIOS.ROM")
            try Data(repeating: 0x27, count: 0x18000).write(to: upper)
            try Data(repeating: 0x55, count: 0x46800).write(to: directory.appending(path: "FONT.rom"))
            try Data(repeating: 0x31, count: 0x4000).write(to: directory.appending(path: "Sound86.ROM"))
            let found = library.romStatus().filter(\.isPresent)
            #expect(Set(found.map(\.name)) == ["bios.rom", "font.rom", "sound86.rom"])
            #expect(found.allSatisfy { $0.byteCount == $0.minimumByteCount })

            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.romDirectory = directory
            configuration.deterministic = true
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            core.reset()
            #expect(core.romLoadStatus.loadedSettings == ["SND_ROM", "FONT_ROM"])
            try core.setSetting("USE_BIOS", to: "true")
            try core.setSetting("SND_ROM", to: "false")
            try core.setSetting("FONT_ROM", to: "false")
            core.reset()
            #expect(core.romLoadStatus.loadedSettings == ["USE_BIOS"])
            #expect(try core.readMemory(address: 0xe8000, count: 1) == [0x27])

            // The fallback for an absent PC-98 font can use just a PC-88 bank.
            try FileManager.default.removeItem(at: directory.appending(path: "FONT.rom"))
            let bank = directory.appending(path: "kanji2.rom")
            let data = base.appending(path: "bank.dat")
            try FileManager.default.createSymbolicLink(at: bank, withDestinationURL: data)
            try core.setSetting("FONT_ROM", to: "true")
            core.reset()
            #expect(core.romLoadStatus.loadedSettings == ["USE_BIOS"])
            #expect(library.romStatus().first { $0.name == "KANJI2.ROM" }?.isPresent == false)
            try Data(repeating: 0x71, count: 0x20000).write(to: data)
            core.reset()
            #expect(core.romLoadStatus.loadedSettings == ["USE_BIOS", "FONT_ROM"])
            #expect(library.romStatus().first { $0.name == "KANJI2.ROM" }?.byteCount == 0x20000)
            try core.setSetting("FONT_ROM", to: "false")

            // Case-sensitive volumes can contain several nonstandard spellings.
            let distinct = !FileManager.default.fileExists(atPath: bios.path)
            if folder != nil { #expect(distinct, "NP2A_TEST_ROM_ROOT needs a case-sensitive file system") }
            guard distinct else { return }
            try Data(repeating: 0x42, count: 0x18001).write(to: directory.appending(path: "Bios.rom"))
            core.reset()
            #expect(core.romLoadStatus.loadedSettings.isEmpty)
            #expect(library.romStatus().first { $0.name == "bios.rom" }?.isPresent == false)
            #expect(library.romStatus().first { $0.name == "bios.rom" }?.hasNameConflict == true)
            try Data(repeating: 0x61, count: 0x18002).write(to: bios)
            core.reset()
            #expect(core.romLoadStatus.loadedSettings == ["USE_BIOS"])
            #expect(try core.readMemory(address: 0xe8000, count: 1) == [0x61])
            #expect(library.romStatus().first { $0.name == "bios.rom" }?.byteCount == 0x18002)
            #expect(library.romStatus().allSatisfy { !$0.hasNameConflict })
            // A truncated standard file must not select a different ROM.
            try Data([0]).write(to: bios)
            core.reset()
            #expect(core.romLoadStatus.loadedSettings.isEmpty)
            #expect(library.romStatus().first { $0.name == "bios.rom" }?.isTooSmall == true)
        }

        @Test(arguments: CoreKind.allCases)
        func truncatedImagesLeaveTheSameBytesAsMissingFiles(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            try core.setSetting("MEMswtch", to: "48 05 04 20 01 00 00 2e")
            try core.setSetting("USE_BIOS", to: "true")
            var images: [(String, UInt32, Int)] = [
                ("bios.rom", 0xe8000, 0x18000),
                ("sound86.rom", 0xcc000, 0x4000),
                ("gpib.rom", 0xd4000, 0x2000)
            ]
            if kind == .pc9821 {
                try core.setSetting("IDE_BIOS", to: "true")
                images.append(("ide.rom", 0xd8000, 0x2000))
            }
            core.reset()
            let missing = try images.map { try core.readMemory(address: $0.1, count: $0.2) }
            #expect(core.romLoadStatus.loadedSettings.isEmpty)
            #expect(!core.romLoadStatus.restored)
            let keys = ["USE_BIOS", "SND_ROM", "GPIB_ROM", "IDE_BIOS"]
            for (index, image) in images.enumerated() {
                let (name, address, size) = image
                let file = base.appending(path: name)
                for count in [0, 1, size / 2, size - 1, size, size + 1] {
                    try Data(repeating: 0x67, count: count).write(to: file)
                    core.reset()
                    let actual = try core.readMemory(address: address, count: size)
                    #expect(core.romLoadStatus.loadedSettings == (count < size ? [] : [keys[index]]))
                    if count < size {
                        let mismatch = actual.indices.first { actual[$0] != missing[index][$0] }
                        #expect(mismatch == nil, "\(kind) \(name) \(count) bytes")
                    } else {
                        #expect(actual.prefix(64).allSatisfy { $0 == 0x67 }, "\(kind) \(name) \(count) bytes")
                    }
                }
                try FileManager.default.removeItem(at: file)
                #expect(core.romLoadStatus.loadedSettings == [keys[index]])
            }
            // A short board-specific image must not suppress the generic one.
            try Data(repeating: 0xb3, count: 0x3fff).write(to: base.appending(path: "sound86.rom"))
            try Data(repeating: 0x5a, count: 0x4000).write(to: base.appending(path: "sound.rom"))
            core.reset()
            let board = try core.readMemory(address: 0xcc000, count: 0x4000)
            #expect(board.allSatisfy { $0 == 0x5a })
            #expect(core.romLoadStatus.loadedSettings == ["SND_ROM"])
        }

        @Test(arguments: CoreKind.allCases)
        func scsiImageLengthAndBankSelection(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            let disk = base.appending(path: "scsi.hdi")
            try EmulatorCore.createHardDisk(at: disk, format: .hdi, sizeMB: 5)
            try core.setHardDisk(.scsi(0), url: disk)
            let file = base.appending(path: "scsi.rom")
            func readBank(_ selector: UInt8) throws -> [UInt8] {
                try core.debugOut8(port: 0xcc0, value: 0x30)
                try core.debugOut8(port: 0xcc2, value: selector)
                return try core.readMemory(address: 0xd2000, count: 0x2000)
            }
            core.reset()
            let fallback = try readBank(0)
            try Data().write(to: file)
            core.reset()
            #expect(core.romLoadStatus.loadedSettings.isEmpty)
            #expect(try readBank(0) == fallback)
            // The controller accepts a single bank too. Shorter images
            // have zero padding in the board's reset buffer.
            for count in [0x1000, 0x2000, 0x4000] {
                let low = Data(repeating: 0x51, count: min(count, 0x2000))
                let high = Data(repeating: 0x52, count: count - low.count)
                try (low + high).write(to: file)
                core.reset()
                let first = try readBank(0)
                #expect(core.romLoadStatus.loadedSettings == ["SCSI_ROM"])
                #expect(first.prefix(low.count).allSatisfy { $0 == 0x51 })
                #expect(first.dropFirst(low.count).allSatisfy { $0 == 0 })
                let second = try readBank(0x40)
                #expect(second.allSatisfy { $0 == (high.isEmpty ? 0 : 0x52) })
                #expect(try readBank(0) == first)
            }
            try core.setSetting("SCSI_ROM", to: "false")
            #expect(core.romLoadStatus.loadedSettings == ["SCSI_ROM"])
            core.reset()
            #expect(core.romLoadStatus.loadedSettings.isEmpty)
            #expect(try readBank(0) == fallback)
        }

        @Test func pciImageSwitchesWithoutLosingTheIDEBank() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: .pc9821)
            try core.setSetting("USE98PCI", to: "true")
            try core.setSetting("USE_BIOS", to: "true")
            try core.setSetting("IDE_BIOS", to: "true")
            let ide = Data(repeating: 0x6e, count: 0x2000)
            let bank = base.appending(path: "bank0.bin")
            let specific = base.appending(path: "pci.rom")
            let state = base.appending(path: "pci.s0")
            let empty = base.appending(path: "no-pci-rom.s0")
            try ide.write(to: base.appending(path: "bank3.bin"))
            func select(_ bank: UInt8) throws -> UInt8 {
                try core.debugOut8(port: 0x63c, value: bank)
                return try core.readMemory(address: 0xd8000, count: 1)[0]
            }
            core.reset()
            #expect(try select(1) == 0x6e) // Missing PCI dump.
            #expect(core.romLoadStatus.loadedSettings == ["IDE_BIOS"])
            let original = try core.readMemory(address: 0xd8000, count: 0x8000)
            try core.saveState(to: empty)
            try Data(repeating: 0xc1, count: 0x8000).write(to: bank)
            try core.setSetting("PCI_ROM", to: "false")
            core.reset()
            #expect(try select(1) == 0x6e)
            try core.setSetting("PCI_ROM", to: "true")
            try core.setSetting("USE98PCI", to: "false")
            core.reset()
            #expect(try select(1) == 0x6e)
            try core.setSetting("USE98PCI", to: "true")
            core.reset()
            #expect(try select(2) == 0x6e)
            #expect(try select(1) == 0xc1)
            #expect(try select(0xfd) == 0xc1)
            let window = try core.readMemory(address: 0xd8000, count: 0x8000)
            #expect(window.prefix(0x4000).allSatisfy { $0 == 0xc1 })
            #expect(window.suffix(0x4000).elementsEqual(original.suffix(0x4000)))
            #expect(try select(0xfe) == 0x6e)
            #expect(try core.readMemory(address: 0xd8000, count: 0x8000) == original)
            for bank in [UInt8(0), 2, 3, 0xfc, 0xfe, 0xff] {
                #expect(try select(1) == 0xc1)
                #expect(try select(bank) == 0x6e)
            }

            // Capturing a selected bank must preserve both the live ROM and
            // the invisible IDE bytes even across a complete machine reset.
            #expect(try select(1) == 0xc1)
            try core.saveState(to: state)
            try Data(repeating: 0x3d, count: 0x8000).write(to: specific)
            core.reset()
            #expect(try core.readMemory(address: 0xd8000, count: 1)[0] == 0x6e)
            #expect(try select(1) == 0x3d)
            try core.loadState(from: state)
            #expect(try core.readMemory(address: 0xd8000, count: 1)[0] == 0xc1)
            #expect(try select(2) == 0x6e)
            #expect(try select(1) == 0xc1)

            try Data(repeating: 0xab, count: 0x7fff).write(to: specific)
            core.reset()
            #expect(try select(1) == 0x6e) // The primary file was present but short.
            #expect(core.romLoadStatus.loadedSettings == ["IDE_BIOS"])
            try FileManager.default.removeItem(at: specific)
            core.reset()
            #expect(try select(1) == 0xc1)
            // A state with no dump must not inherit the current mapping.
            #expect(core.romLoadStatus.loadedSettings == ["IDE_BIOS", "PCI_ROM"])
            try core.loadState(from: empty)
            #expect(core.romLoadStatus.restored && core.romLoadStatus.loadedSettings.isEmpty)
            #expect(try select(1) == 0x6e)
            #expect(try core.readMemory(address: 0xd8000, count: 0x8000) == original)
            core.reset()
            #expect(try select(1) == 0xc1)
            try core.setSetting("PCI_ROM", to: "false")
            core.reset()
            #expect(try select(1) == 0x6e)
            // Rebuild the selected bank and its port from the state even
            // after removing the image. A new reset uses the current files.
            try FileManager.default.removeItem(at: bank)
            try core.loadState(from: state)
            #expect(core.romLoadStatus.restored && core.romLoadStatus.loadedSettings.isEmpty)
            #expect(try core.readMemory(address: 0xd8000, count: 0x8000) == window)
            #expect(try select(2) == 0x6e)
            #expect(try select(1) == 0xc1)
            core.reset()
            #expect(!core.romLoadStatus.restored)
            #expect(core.romLoadStatus.loadedSettings == ["IDE_BIOS"])
            #expect(try select(1) == 0x6e)
        }
    }
}
