//
// CoreFacadeTests.swift: facade additions of API version 2.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2CoreAPI
import Testing
@testable import NP2Kit

private extension BoardResource {
    var isPort: Bool {
        if case .ioPort = self { return true }
        return false
    }
}

extension BootTests {
    @Suite struct CoreFacadeTests {
        @Test func apiVersion() {
            let expected = Int(NP2A_API_VERSION)
            #expect(expected == 9) // Per-flip delivery includes the rendered frame identifier.
            for kind in CoreKind.allCases {
                #expect(EmulatorCore.apiVersion(kind: kind) == expected)
                #expect(CoreCatalog(kind).apiVersion == expected)
            }
        }

        @Test(arguments: CoreKind.allCases) func createsBlankFloppiesAndInsertsThem(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)

            for format in NewFloppyFormat.allCases {
                let url = base.appending(path: "blank-\(format.rawValue).\(format.fileExtension)")
                try EmulatorCore.createFloppy(at: url, format: format, label: "TEST")
                let size = try #require(try url.resourceValues(forKeys: [.fileSizeKey]).fileSize)
                switch format {
                case .raw2HD: #expect(size == TestDisks.raw2HDSize)
                case .raw144: #expect(size == 80 * 2 * 18 * 512)
                case .d88_2HD, .d88_2DD: #expect(size >= 0x2b0)
                }
                try core.insertFloppy(drive: 1, url: url)
                core.run(frames: 2)
                let state = core.floppyState(drive: 1)
                #expect(state.path.map { URL(fileURLWithPath: $0).lastPathComponent } == url.lastPathComponent)
                #expect(state.isReady || state.isPending)
                try core.ejectFloppy(drive: 1)
                #expect(core.floppyState(drive: 1).isEmpty)
            }
        }

        @Test(arguments: CoreKind.allCases) func readOnlyInsertIsReported(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            let url = base.appending(path: "ro.d88")
            try EmulatorCore.createFloppy(at: url, format: .d88_2HD)
            try core.insertFloppy(drive: 0, url: url, readOnly: true)
            core.run(frames: 120)
            let state = core.floppyState(drive: 0)
            #expect(state.isReady)
            #expect(state.isReadOnly)
        }

        @Test(arguments: CoreKind.allCases) func floppyChangeAtSaveAndLoad(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            let disk = base.appending(path: "protected.hdm")
            try TestDisks.writeBootFloppy(to: disk)
            let empty = base.appending(path: "empty.np2s")
            let full = base.appending(path: "full.np2s")
            core.run(frames: 4)
            try core.saveState(to: empty)
            try core.insertFloppy(drive: 0, url: disk, readOnly: true)
            let pending = core.floppyState(drive: 0)
            #expect(pending.isPending && pending.isReadOnly)
            #expect(try core.imagesInUse().contains { $0.unit == "fdd0" && $0.path == disk.path })
            try core.saveState(to: full)
            try core.ejectFloppy(drive: 0)
            try core.loadState(from: full)
            core.run(frames: 40)
            let loaded = core.floppyState(drive: 0)
            #expect(loaded.isReady && loaded.isReadOnly && loaded.path == disk.path)
            try core.insertFloppy(drive: 0, url: disk)
            try core.loadState(from: empty)
            core.run(frames: 40)
            #expect(core.floppyState(drive: 0).isEmpty)
            try core.insertFloppy(drive: 0, url: disk)
            core.run(frames: 40)
            #expect(core.floppyState(drive: 0).isReady)
            try core.loadState(from: empty)
            #expect(core.floppyState(drive: 0).isEmpty)
        }

        @Test(arguments: CoreKind.allCases) func floppyChangeDoesNotOutliveTheMachine(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "old.hdm")
            try TestDisks.writeBootFloppy(to: disk)
            do {
                let core = try BootTests.makeCore(base: base, kind: kind)
                core.run(frames: 2)
                try core.insertFloppy(drive: 0, url: disk)
                #expect(core.floppyState(drive: 0).isPending)
            }
            let next = try BootTests.makeCore(base: base, kind: kind)
            next.run(frames: 40)
            #expect(next.floppyState(drive: 0).isEmpty)
        }

        @Test(arguments: CoreKind.allCases) func floppyDriveAvailability(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "boot.hdm")
            let bad = base.appending(path: "bad.hdm")
            try TestDisks.writeBootFloppy(to: disk)
            try Data("no image".utf8).write(to: bad)
            let core = try BootTests.makeCore(base: base, kind: kind)
            try core.setSetting("FDDRIVE2", to: "false")
            #expect(core.driveStatus.floppyInstalled(1))
            core.reset()
            #expect(!core.driveStatus.floppyInstalled(1))
            #expect(throws: EmulatorError.invalidArgument) { try core.insertFloppy(drive: 1, url: disk) }
            #expect(throws: EmulatorError.io) { try core.insertFloppy(drive: 0, url: bad) }
            core.run(frames: 3)
            while core.pollMessage() != nil {}
            try core.insertFloppy(drive: 0, url: bad)
            core.run(frames: 40)
            #expect(core.floppyState(drive: 0).isEmpty)
            #expect(core.pollMessage().map(CoreMessage.init) == .floppyNotOpened(0))
            // Opening a boot image and immediately choosing Reset must
            // report the same failure, even before the disk-change delay.
            try core.insertFloppy(drive: 0, url: bad)
            core.reset()
            #expect(core.floppyState(drive: 0).isEmpty)
            #expect(core.pollMessage().map(CoreMessage.init) == .floppyNotOpened(0))
            core.run(frames: 40)
            #expect(core.pollMessage() == nil)
        }

        /// A CD change takes several seconds of guest time. The user's
        /// chosen disc must already be visible to the app and to a save.
        @Test func discChangesAndState() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let a = base.appending(path: "CD 1.iso")
            let b = base.appending(path: "CD 2.iso")
            let bad = base.appending(path: "not-a-disc.iso")
            let state = base.appending(path: "new-disc.np2s")
            var iso = Data(count: 64 * 2048)
            iso.replaceSubrange(32768..<32775, with: [1] + Array("CD001".utf8) + [1])
            iso[32768 + 129] = 8
            try iso.write(to: a)
            try iso.write(to: b)
            try Data("bad".utf8).write(to: bad)
            do {
                let core = try BootTests.makeCore(base: base, kind: .pc9821)
                _ = try #require(core.cdDrive)
                #expect(throws: EmulatorError.io) { try core.setCD(url: bad) }
                try core.setCD(url: a)
                #expect(core.cdPath == a.path)
                #expect(throws: EmulatorError.io) { try core.setCD(url: bad) }
                #expect(core.cdPath == a.path)
                try core.setCD(url: b)
                #expect(core.cdPath == b.path)
                #expect(try core.imagesInUse().contains { $0.kind == "cd" && $0.path == b.path })
                try core.saveState(to: state)
                try core.setCD(url: nil)
                #expect(core.cdPath == nil)
                try core.loadState(from: state)
                #expect(core.cdPath == b.path)
                try core.setCD(url: a)
                try core.loadState(from: state)
                #expect(core.cdPath == b.path)
                try core.setCD(url: a)
                try core.setCD(url: nil)
                core.run(frames: 400)
                #expect(core.cdPath == nil)
                try core.setCD(url: b)
                try core.setCD(url: a)
                core.reset()
                #expect(core.cdPath == a.path)
                try core.setCD(url: b)
                core.run(frames: 400)
                #expect(core.cdPath == b.path)
                try core.setCD(url: a)
                try FileManager.default.removeItem(at: a)
                core.run(frames: 400)
                #expect(core.cdPath == nil)
                #expect(core.pollMessage().map(CoreMessage.init) == .cdNotOpened)
                try iso.write(to: a)
                try core.setCD(url: b)
                try core.setCD(url: a)
            }
            let fresh = try BootTests.makeCore(base: base, kind: .pc9821)
            try fresh.setCD(url: b)
            #expect(fresh.cdPath == b.path)
            fresh.run(frames: 400)
            #expect(fresh.cdPath == b.path)
        }

        @Test(arguments: [NewHardDiskFormat.nhd, .hdi]) func minimumHardDisk(format: NewHardDiskFormat) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "small.\(format.fileExtension)")
            try EmulatorCore.createHardDisk(at: disk, format: format, sizeMB: 1)
            let size = try disk.resourceValues(forKeys: [.fileSizeKey]).fileSize
            #expect(size == (format == .nhd ? 512 : 4096) + 15 * 8 * 17 * 512)
        }

        @Test(arguments: [NewHardDiskFormat.nhd, .hdi])
        func installerCanWriteBootSector(format: NewHardDiskFormat) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let standard = base.appending(path: "standard.\(format.fileExtension)")
            let empty = base.appending(path: "empty.\(format.fileExtension)")
            try EmulatorCore.createHardDisk(at: standard, format: format, sizeMB: 1)
            try EmulatorCore.createHardDisk(at: empty, format: format, sizeMB: 1, emptyBootSector: true)
            let old = try Data(contentsOf: standard)
            let new = try Data(contentsOf: empty)
            let header = format == .nhd ? 512 : 4096
            #expect(format.supportsEmptyBootSector)
            try #require(old.count == new.count && old.count >= header + 512)
            #expect(old.prefix(header) == new.prefix(header))
            #expect(old[header + 4 ..< header + 8] == Data("IPL1".utf8))
            #expect(old[header + 510] == 0x55 && old[header + 511] == 0xaa)
            #expect(old.dropFirst(header + 512) == new.dropFirst(header + 512))
            #expect(new.dropFirst(header).allSatisfy { $0 == 0 })
        }

        @Test(arguments: [NewHardDiskFormat.thd, .vhd])
        func unsupportedBootSectorOptionDoesNotReplaceDisk(format: NewHardDiskFormat) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "disk.\(format.fileExtension)")
            let marker = Data("original".utf8)
            try marker.write(to: disk)
            #expect(!format.supportsEmptyBootSector)
            #expect(throws: EmulatorError.invalidArgument) {
                try EmulatorCore.createHardDisk(at: disk, format: format, sizeMB: 5, emptyBootSector: true)
            }
            #expect(try Data(contentsOf: disk) == marker)
        }

        @Test func createsHardDisks() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            for format in NewHardDiskFormat.allCases {
                let url = base.appending(path: "disk.\(format.fileExtension)")
                let mb = max(format.sizeRange.lowerBound, 5)
                try EmulatorCore.createHardDisk(at: url, format: format, sizeMB: mb)
                let size = try #require(try url.resourceValues(forKeys: [.fileSizeKey]).fileSize)
                switch format {
                case .nhd, .hdi:
                    // Header plus every sector.
                    #expect(size >= mb * 1000 * 1000, "\(format): \(size) bytes")
                case .thd, .vhd:
                    // Header, IPL sector and a zero-filled sparse extent.
                    let header = format == .thd ? 256 : 220
                    let track = 8 * 33 * 256
                    let capacity = mb * 1024 * 1024
                    #expect(size == header + (format == .thd ? (capacity / track) * track : capacity))
                    let file = try FileHandle(forReadingFrom: url)
                    defer { try? file.close() }
                    try file.seek(toOffset: UInt64(header))
                    let data = try #require(try file.read(upToCount: 256))
                    #expect(data.count == 256 && data[254] == 0x55 && data[255] == 0xaa)
                    #expect(data.first == 0xeb)
                    try file.seek(toOffset: UInt64(size - 256))
                    #expect(try file.read(upToCount: 256) == Data(count: 256))
                }
            }
            #expect(throws: EmulatorError.invalidArgument) {
                try EmulatorCore.createHardDisk(at: base.appending(path: "big.thd"), format: .thd, sizeMB: 1000)
            }
            // One past the end of each range the core checks, and 0: refused,
            // and no file left behind. (NHD goes up to NHD_MAXSIZE2 in
            // the core; New Disk Image's own limit is checked below, without
            // creating an image that large.)
            for (format, size) in [(NewHardDiskFormat.thd, 257), (.vhd, 513), (.nhd, 0), (.hdi, 0),
                                   (.hdi, 4113), (.thd, 4), (.vhd, 1)] {
                let url = base.appending(path: "refused-\(size).\(format.fileExtension)")
                #expect(throws: EmulatorError.invalidArgument, "\(format) \(size) MB") {
                    try EmulatorCore.createHardDisk(at: url, format: format, sizeMB: size)
                }
                #expect(!FileManager.default.fileExists(atPath: url.path), "\(format) \(size) MB")
            }
        }

        /// New Disk Image's size field: whole numbers in the format's range;
        /// the core's ranges hold every size it offers.
        @Test func newDiskSizeField() {
            for format in NewHardDiskFormat.allCases {
                for large in [false, true] {
                    let range = format.sizeRange(allowingLargeImages: large)
                    #expect(format.size(from: "\(range.lowerBound)", allowingLargeImages: large) == range.lowerBound)
                    #expect(format.size(from: "\(range.upperBound)", allowingLargeImages: large) == range.upperBound)
                    #expect(format.size(from: "\(range.upperBound + 1)", allowingLargeImages: large) == nil)
                    #expect(format.size(from: "0", allowingLargeImages: large) == nil)
                    #expect(format.size(from: "99999999", allowingLargeImages: large) == nil)
                    #expect(format.size(from: "", allowingLargeImages: large) == nil)
                    #expect(format.size(from: "40 MB", allowingLargeImages: large) == nil)
                    #expect(format.size(from: "-5", allowingLargeImages: large) == nil)
                }
            }
            // The GUI pass typed 99999 for an NHD image.
            #expect(NewHardDiskFormat.nhd.size(from: "99999", allowingLargeImages: false) == nil)
            #expect(NewHardDiskFormat.nhd.size(from: "99999", allowingLargeImages: true) == 99999)
            #expect(NewHardDiskFormat.nhd.size(from: "32,767", allowingLargeImages: false) == 32767)
            #expect(NewHardDiskFormat.nhd.size(from: "３２７６７", allowingLargeImages: false) == 32767)
            #expect(NewHardDiskFormat.nhd.size(from: "３２７６８", allowingLargeImages: false) == nil)
            #expect(NewHardDiskFormat.hdi.sizeRange == 1...4112)
            #expect(NewHardDiskFormat.vhd.fileExtension == "hdd")
            #expect(NewHardDiskFormat.thd.sizeRange == 5...256)
            #expect(NewHardDiskFormat.vhd.sizeRange == 2...512)
            #expect(NewHardDiskFormat.nhd.sizeRange(allowingLargeImages: true).upperBound <= Int(UInt32.max / 1024 / 2))
        }

        @Test func hardDiskSlotsRoundTrip() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            let url = base.appending(path: "slot.nhd")
            try EmulatorCore.createHardDisk(at: url, format: .nhd, sizeMB: 5)
            for slot in [DiskSlot.ide(0), .ide(2), .scsi(1)] {
                try core.setHardDisk(slot, url: url)
                #expect(core.hardDiskPath(slot).map { URL(fileURLWithPath: $0).lastPathComponent } == "slot.nhd")
                try core.setHardDisk(slot, url: nil)
                #expect(core.hardDiskPath(slot) == nil)
            }
            // IDE unit 1 (primary slave, IDE2TYPE) is the CD-ROM drive in the
            // default configuration, and MachineSettings agrees.
            #expect(core.cdDrive == 1)
            #expect((1...4).map { core.setting("IDE\($0)TYPE") } == ["1", "2", "1", "1"])
            #expect(MachineSettings(kind: .pc9821).ideTypes == [.hardDisk, .cdrom, .hardDisk, .hardDisk])
            #expect(throws: EmulatorError.invalidArgument) {
                try core.setHardDisk(.ide(1), url: url)
            }
            // np2cfg holds four SCSI paths; units 4-7 are not addressable.
            for slot in [DiskSlot.ide(4), .scsi(4), .scsi(7)] {
                #expect(throws: EmulatorError.invalidArgument) {
                    try core.setHardDisk(slot, url: url)
                }
                #expect(core.hardDiskPath(slot) == nil)
            }
        }

        /// The hard disk lamp lights when the BIOS reads the boot sector of a
        /// blank hard disk (no floppy in the drives) and stays lit for the
        /// frame of the access and the four after it; the CD-ROM lamp stays
        /// dark.
        @Test(arguments: CoreKind.allCases) func hardDiskLampFollowsAccesses(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            let image = base.appending(path: "blank.hdi")
            try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
            try core.setHardDisk(.ide(0), url: image)
            core.reset()
            var litFrames: [Int] = []
            var cdLit = false
            for frame in 0..<600 {
                core.run(frames: 1)
                let status = core.driveStatus
                if status.hardDiskAccess { litFrames.append(frame) }
                if status.cdAccess { cdLit = true }
            }
            #expect(!litFrames.isEmpty)
            #expect(!cdLit)
            // Each run of lit frames lasts at least the five-frame hold.
            var runs: [Int] = []
            for (index, frame) in litFrames.enumerated() {
                if index > 0, litFrames[index - 1] == frame - 1 { runs[runs.count - 1] += 1 } else { runs.append(1) }
            }
            #expect(runs.allSatisfy { $0 >= 5 }, "lit runs: \(runs)")
        }

        /// BoardResources (what the Sound pane's board options and cautions
        /// say) agrees with what the core sets up at reset, above all for the
        /// PC-9801-86 + 118 pairs, where board118_reset and cs4231io_reset
        /// move the 118's FM port and interrupts away from the 86's.
        @Test(arguments: CoreKind.allCases) func boardResourcesMatchTheCore(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            var checked = 0
            // 45h and 46h have a Sound Blaster 16, which NP2A_SB16=0 builds lack.
            let sounds = EmulatorCore.hasFeature(.soundBlaster16, kind: kind) ? ["08", "68", "45", "46"] : ["08", "68"]
            for sound in sounds {
                for opt86 in ["7f", "7e", "73", "6f", "77", "7b"] {
                    for io118 in ["0188", "0288"] {
                        for (pcm, fm) in [(12, 12), (3, 10), (10, 13), (5, 3)] {
                            let values = ["SNDboard": sound, "opt86BRD": opt86, "opt118io": io118,
                                          "opt118ip": "\(pcm)", "opt118if": "\(fm)", "opt118dm": "1"]
                            for (key, value) in values { try core.setSetting(key, to: value) }
                            core.reset()
                            let actual = try core.debugSoundResources()
                            let board = try #require(BoardResources.board118(values))
                            let label = values.sorted { $0.key < $1.key }.map { "\($0.key)=\($0.value)" }
                                .joined(separator: " ")
                            #expect(actual.fmPort118 == board.ioPort, "\(label)")
                            #expect(actual.irq118 == board.pcmInterrupt ?? 0xff, "\(label)")
                            #expect(actual.dma118 == 1, "\(label)")
                            // The FM timer: on OPNA 1 next to an 86, else OPNA 0;
                            // without an interrupt its irq stays as opna_reset
                            // left it (0xff: none).
                            #expect(actual.opnaIRQ[board.withPC9801_86 ? 1 : 0] == board.fmInterrupt ?? 0xff, "\(label)")
                            let uses = BoardResources.uses(values).uses
                            #expect(uses.contains(.init(board: .pc9801_118, resource: .ioPort(board.ioPort))))
                            if let pcm = board.pcmInterrupt {
                                #expect(uses.contains(.init(board: .pc9801_118, resource: .interrupt(pcm))))
                            }
                            if board.withPC9801_86 {
                                // The 86: 0188h + base, and its interrupt when on.
                                let port86 = uses.first { $0.board == .pc9801_86 && $0.resource.isPort }
                                #expect(port86?.resource == .ioPort(0x188 + actual.opnaBase[0]), "\(label)")
                                let irq86 = uses.first { $0.board == .pc9801_86 && !$0.resource.isPort }
                                if let irq86 {
                                    #expect(irq86.resource == .interrupt(actual.opnaIRQ[0]), "\(label)")
                                }
                                #expect((irq86 != nil) == (Int(opt86, radix: 16)! & 0x10 != 0))
                                // Never both on one port or interrupt.
                                #expect(port86?.resource != .ioPort(board.ioPort), "\(label)")
                            }
                            checked += 1
                        }
                    }
                }
            }
            #expect(checked == sounds.count * 6 * 2 * 4)
            // Mate-X PCM: the same CS4231 interrupt table.
            for irq in [3, 5, 10, 12] {
                let values = ["SNDboard": "60", "optwssip": "\(irq)", "optwssdm": "3"]
                for (key, value) in values { try core.setSetting(key, to: value) }
                core.reset()
                let actual = try core.debugSoundResources()
                let uses = BoardResources.uses(values).uses
                #expect(uses.contains(.init(board: .mateXPCM, resource: .interrupt(actual.irq118))), "optwssip=\(irq)")
                #expect(actual.dma118 == 3)
            }
        }

        /// A configured image that has gone (moved, deleted) since it was
        /// set: the reset reports it as the core's "IDE#n file open error",
        /// which CoreMessage turns into the slot, and the slot keeps its
        /// path (the app names the file).
        @Test(arguments: CoreKind.allCases) func missingHardDiskImageMessage(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            while core.pollMessage() != nil {}
            for slot in [DiskSlot.ide(0), .scsi(1)] {
                let image = base.appending(path: "gone.hdi")
                try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
                try core.setHardDisk(slot, url: image)
                try FileManager.default.removeItem(at: image)
                core.reset()
                var messages: [EmulatorMessage] = []
                while let message = core.pollMessage() { messages.append(message) }
                #expect(messages.map(CoreMessage.init) == [.hardDiskNotOpened(slot, inUse: false)], "\(messages)")
                #expect(core.hardDiskPath(slot).map { URL(fileURLWithPath: $0).lastPathComponent } == "gone.hdi")
                try core.setHardDisk(slot, url: nil)
                core.reset()
                #expect(core.pollMessage() == nil)
            }
        }

        /// Upstream ends the process when the emulated IDE controller gets a
        /// command it does not know (cbus/ideio.c, panic(): exit(1)), which
        /// any guest can send. In NP2A the core resets the machine instead,
        /// once the frame is over, and the app is told once, however often
        /// the guest repeats the command.
        @Test func unknownIDECommandResetsTheMachine() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            let disk = base.appending(path: "ide.hdi")
            try EmulatorCore.createHardDisk(at: disk, format: .hdi, sizeMB: 5)
            try core.setHardDisk(.ide(0), url: disk)
            core.reset()
            core.run(frames: 2)
            while core.pollMessage() != nil {}
            #expect(try core.debugExit() == EmulatorCore.DebugExit(count: 0, status: 0, place: "", isPending: false))
            let panic = CoreMessage.ideControllerFailed(detail: "ideio: unknown command ff")
            let reset = CoreMessage.machineReset(detail: "exit(1) at ideio.c:390", explained: true)

            // From the host, between frames: the reset comes with the next.
            try core.debugOut8(port: 0x064e, value: 0xff)
            #expect(try core.debugExit() == EmulatorCore.DebugExit(count: 1, status: 1, place: "ideio.c:390", isPending: true))
            core.run(frames: 1)
            #expect(try core.debugExit().isPending == false)
            var messages: [CoreMessage] = []
            while let message = core.pollMessage() { messages.append(CoreMessage(message)) }
            #expect(messages == [panic, reset])

            // From the guest, in a loop: a boot sector that sends the command
            // over and over. Each boot ends in one reset and one message.
            let code: [UInt8] = [
                0xfa,               // cli
                0xba, 0x4e, 0x06,   // mov dx, 064Eh    (IDE command)
                0xb0, 0xff,         // mov al, 0FFh     (no such command)
                0xee,               // again: out dx, al
                0xeb, 0xfd,         // jmp again
            ]
            var image = Data(count: TestDisks.raw2HDSize)
            image.replaceSubrange(0..<code.count, with: code)
            let floppy = base.appending(path: "panic.hdm")
            try image.write(to: floppy)
            try core.insertFloppy(drive: 0, url: floppy)
            core.reset()
            while core.pollMessage() != nil {}
            let before = try core.debugExit().count
            var frames = 0
            while try core.debugExit().count == before, frames < 600 {
                core.run(frames: 1)
                frames += 1
            }
            let exit = try core.debugExit()
            #expect(exit.count > before + 1, "the guest looped: \(exit.count - before) calls")
            #expect(!exit.isPending && exit.place == "ideio.c:390")
            messages = []
            while let message = core.pollMessage() { messages.append(CoreMessage(message)) }
            #expect(messages == [panic, reset])
            // The machine was reset and boots the same sector again.
            core.run(frames: 600)
            messages = []
            while let message = core.pollMessage() { messages.append(CoreMessage(message)) }
            #expect(!messages.isEmpty && messages.count % 2 == 0 && messages.allSatisfy { $0 == panic || $0 == reset },
                    "\(messages)")
        }

        @Test(arguments: CoreKind.allCases) func scsiUnitsFourToSevenStayDisconnected(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            // A spurious disk at reset installs the SCSI BIOS even when
            // the unit is disconnected immediately afterwards. Check the
            // guest-visible signature as well as the host's device table.
            func scsiBIOS() throws -> [UInt8] {
                try core.readMemory(address: 0xd2009, count: 3)
            }
            let signature: [UInt8] = [0x55, 0xaa, 0x02]  // cbus/scsibios.res
            #expect(try scsiBIOS() != signature)
            // Point the fields after np2cfg.scsihdd at a valid image.
            let image = base.appending(path: "phantom.hdi")
            try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
            for key in ["fontfile", "biospath", "hdrvroot"] {
                try core.setSetting(key, to: image.path)
                #expect(core.setting(key) == image.path)
            }
            let phantomUnits = Array(0x24...0x27)
            core.reset()
            #expect(try scsiBIOS() != signature)
            #expect(phantomUnits.filter { core.debugUnitConnected($0) } == [])
            // Control: a real disk brings in the BIOS.
            try core.setHardDisk(.scsi(0), url: image)
            core.reset()
            #expect(try scsiBIOS() == signature)
            #expect(core.debugUnitConnected(0x20))
            #expect(phantomUnits.filter { core.debugUnitConnected($0) } == [])
            core.run(frames: 10)
            #expect(phantomUnits.filter { core.debugUnitConnected($0) } == [])
            let state = base.appending(path: "phantom.s0")
            try core.saveState(to: state)
            try core.loadState(from: state)
            #expect(core.debugUnitConnected(0x20))
            #expect(phantomUnits.filter { core.debugUnitConnected($0) } == [])
            // No message about units 4-7 reaches the app.
            var messages: [String] = []
            while let message = core.pollMessage() { messages.append(message.text) }
            #expect(messages.filter { $0.hasPrefix("SCSI#") } == [])
        }

        /// Builds with and without the optional parts agree with what the
        /// facade reports. Run it in a default build and in NP2A_SB16=0 /
        /// NP2A_FMGEN=0 builds. With NP2A_TEST_SB16_STATE set to a file
        /// path, a build with SB16 writes its SB16 state there and a build
        /// without SB16 checks that loading that file fails cleanly.
        @Test(arguments: CoreKind.allCases) func optionalFeaturesMatchTheBuild(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            let catalog = CoreCatalog(kind)
            let sb16 = catalog.hasFeature(.soundBlaster16)
            // The build switches reach the test process too (swift test
            // passes its environment on), so MIDI can be checked against
            // NP2A_MIDI itself.
            #expect(catalog.hasFeature(.midi) == (ProcessInfo.processInfo.environment["NP2A_MIDI"] != "0"))
            #expect((core.setting("USEFMGEN") != nil) == catalog.hasFeature(.fmgen))
            #expect((core.setting("optsb16p") != nil) == sb16)
            // The optional keys exist, with metadata and defaults, exactly
            // in builds with their feature.
            let midi = catalog.hasFeature(.midi)
            let neiroKit = EmulatorCore.neiroKitVersion(kind: kind)
            #expect((neiroKit != nil) == midi)
            if let neiroKit {
                #expect(neiroKit.wholeMatch(of: /[0-9]+\.[0-9]+\.[0-9]+/) != nil)
            }
            let optional: [(key: String, present: Bool)] =
                [("USEFMGEN", catalog.hasFeature(.fmgen))] + ["optsb16p", "optsb16d", "optsb16i", "optsb16A"].map { ($0, sb16) }
                + ["volume_V", "sf2_file", "mpu98mod", "smpuAmod", "smpuBmod"].map { ($0, midi) }
            for (key, present) in optional {
                #expect(catalog.keys.contains(key) == present, "\(key)")
                #expect((EmulatorCore.settingInfo(key, kind: kind) != nil) == present, "\(key)")
                #expect((EmulatorCore.settingDefault(key, kind: kind) != nil) == present, "\(key)")
            }
            let sb16Boards = SoundBoard.all.filter(\.needsSoundBlaster16)
            #expect(sb16Boards.map(\.id) == [0x41, 0x44, 0x45, 0x46, 0x43, 0x42])
            #expect(catalog.soundBoards.count == SoundBoard.all.count - (sb16 ? 0 : sb16Boards.count))

            // A machine set to a Sound Blaster 16 board. A build without
            // SB16 runs it without a sound board, and its states record that,
            // so they load in the same build.
            try core.setSetting("SNDboard", to: "41")
            core.reset()
            core.run(frames: 30)
            let state = base.appending(path: "sb16.s0")
            try core.saveState(to: state)
            try core.loadState(from: state)
            core.run(frames: 5)
            // What a build with SB16 writes for that machine: its FM board
            // record names board 0x41 (no change in such a build).
            let sb16State = base.appending(path: "sb16-board.s0")
            try Self.copyState(state, to: sb16State, soundBoard: 0x41)
            while core.pollMessage() != nil {}
            // (The state across builds is the PC-9821 machine's.)
            let crossBuildState = ProcessInfo.processInfo.environment["NP2A_TEST_SB16_STATE"]
                .map { URL(fileURLWithPath: $0) }.flatMap { kind == .pc9821 ? $0 : nil }
            if sb16 {
                try core.loadState(from: sb16State)
                core.run(frames: 5)
                if let crossBuildState {
                    try? FileManager.default.removeItem(at: crossBuildState)
                    try FileManager.default.copyItem(at: state, to: crossBuildState)
                }
                return
            }
            // Without SB16 such a state does not load; the machine is reset
            // and keeps running, and the app gets an error message.
            var states = [sb16State]
            if let crossBuildState, FileManager.default.fileExists(atPath: crossBuildState.path) {
                states.append(crossBuildState)
            }
            for url in states {
                let framesBefore = core.frameCount
                #expect(throws: EmulatorError.failed) { try core.loadState(from: url) }
                let message = core.pollMessage()
                #expect(message?.level == .error, "\(url.lastPathComponent)")
                #expect(message?.text.contains("Sound Blaster 16") == true, "\(url.lastPathComponent)")
                core.run(frames: 5)
                #expect(core.frameCount == framesBefore + 5)
            }
        }

        /// Copies a state file, changing the sound board that its FMBOARD
        /// record names. Upstream's flagsave_fm() (statsave.c) starts the
        /// record with SOUNDID_INVALID (0xff) and the board ID, 32 bits each;
        /// records start on 16-byte boundaries after the 48-byte file header,
        /// each with a 16-byte header (10-byte name, version, size).
        static func copyState(_ source: URL, to destination: URL, soundBoard: UInt8) throws {
            var data = try Data(contentsOf: source)
            let name = Data("FMBOARD".utf8) + Data(repeating: 0, count: 3)
            var position = data.startIndex + 48
            var record: Int?
            while position + 16 <= data.endIndex {
                let size = data[(position + 12)..<(position + 16)].reversed().reduce(0) { $0 << 8 | Int($1) }
                if data[position..<(position + 10)] == name {
                    record = position + 16
                    break
                }
                position += 16 + ((size + 15) & ~15)
            }
            let start = try #require(record, "no FMBOARD record in \(source.lastPathComponent)")
            #expect(data[start..<(start + 4)] == Data([0xff, 0, 0, 0]))
            data[start + 4] = soundBoard
            try data.write(to: destination)
        }

        @Test(arguments: CoreKind.allCases) func emulatedTimeFollowsFrames(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            core.run(frames: 100)
            let seconds = Double(core.emulatedTimeNanoseconds) / 1e9
            // 100 frames at 56.42 Hz.
            #expect(abs(seconds - 100 / 56.42) < 0.02, "\(seconds) s")
        }

        /// XSHIFT: SHIFT latches on one press and lets go on the next; the
        /// status bar reads the state (np2a_keyboard_locks).
        /// The shared folder (Hostdrv): the three settings round-trip through
        /// np2a.ini, and the core lists the folder as the guest's driver
        /// would, with long names shortened to 8.3 and subdirectories marked,
        /// staying inside the folder. (What needs HOSTDRV.COM in the guest,
        /// mounting the drive and the access bits at work, is not covered.)
        @Test(arguments: CoreKind.allCases) func sharedFolder(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let folder = base.appending(path: "Shared", directoryHint: .isDirectory)
            let fm = FileManager.default
            try fm.createDirectory(at: folder.appending(path: "SUBDIR"), withIntermediateDirectories: true)
            try Data("hello".utf8).write(to: folder.appending(path: "README.TXT"))
            try Data().write(to: folder.appending(path: "a long file name.text"))
            try Data().write(to: folder.appending(path: "SUBDIR/INNER.DAT"))
            do {
                let core = try BootTests.makeCore(base: base, kind: kind)
                #expect(throws: EmulatorError.io) { try core.sharedFolderListing() }
                try core.setSetting("use_hdrv", to: "true")
                try core.setSetting("hdrvroot", to: folder.path(percentEncoded: false))
                try core.setSetting("hdrv_acc", to: "3")
                #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("hdrv_acc", to: "8") }
                let root = try core.sharedFolderListing()
                #expect(root.contains("README.TXT"))
                #expect(root.contains("SUBDIR\\"))
                // The long name gets a short one (ALONGF~1.TEX or the like).
                let short = root.filter { !["README.TXT", "SUBDIR\\"].contains($0) }
                #expect(short.count == 1)
                #expect(short.first.map { $0.contains("~") && $0.count <= 12 } == true, "\(root)")
                let sub = try core.sharedFolderListing("\\SUBDIR")
                #expect(sub.contains("INNER.DAT"))
                #expect(sub.contains(".\\") && sub.contains("..\\"))
                // A path that is not in the folder, or a file, is no directory.
                #expect(throws: EmulatorError.io) { try core.sharedFolderListing("\\NOSUCH") }
                #expect(throws: EmulatorError.io) { try core.sharedFolderListing("\\README.TXT") }
                #expect(throws: EmulatorError.io) { try core.sharedFolderListing("..\\") }
                try core.saveSettings()
            }
            // np2a.ini keeps them.
            let ini = try String(contentsOf: base.appending(path: "np2a.ini"), encoding: .utf8)
            #expect(ini.contains("use_hdrv=true"))
            #expect(ini.contains("hdrvroot=" + folder.path(percentEncoded: false)))
            #expect(ini.contains("hdrv_acc=3"))
            let core = try BootTests.makeCore(base: base, kind: kind)
            #expect(core.setting("hdrvroot") == folder.path(percentEncoded: false))
            #expect(core.setting("hdrv_acc") == "3")
            #expect(try core.sharedFolderListing().contains("README.TXT"))
        }

        @Test(arguments: CoreKind.allCases) func latchedKeysAreReported(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            core.run(frames: 2)
            #expect(EmulatorCore.keyboardLocks.isEmpty)
            // Without XSHIFT a held SHIFT is no lock.
            EmulatorCore.keyDown(PC98Key.shift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks.isEmpty)
            EmulatorCore.keyUp(PC98Key.shift)
            core.run(frames: 1)
            try core.setSetting("XSHIFT", to: "5")
            // As on NP2kai for Windows, the left SHIFT (70h) does not latch,
            // the right one (7Dh) does.
            EmulatorCore.keyDown(PC98Key.shift)
            EmulatorCore.keyUp(PC98Key.shift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks.isEmpty)
            EmulatorCore.keyDown(PC98Key.rightShift)
            EmulatorCore.keyUp(PC98Key.rightShift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks == [.shift])
            EmulatorCore.keyDown(PC98Key.graph)
            EmulatorCore.keyUp(PC98Key.graph)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks == [.shift, .grph])
            EmulatorCore.keyDown(PC98Key.rightShift)
            EmulatorCore.keyUp(PC98Key.rightShift)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks == [.grph])
            // CTRL does not latch with XSHIFT 5.
            EmulatorCore.keyDown(PC98Key.control)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks == [.grph])
            EmulatorCore.keyUp(PC98Key.control)
            EmulatorCore.keyDown(PC98Key.graph)
            EmulatorCore.keyUp(PC98Key.graph)
            core.run(frames: 1)
            #expect(EmulatorCore.keyboardLocks.isEmpty)
        }

        @Test(arguments: CoreKind.allCases) func joystickAndMemoryAccess(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            EmulatorCore.setJoystick(connected: true, buttons: [.up, .button1])
            core.run(frames: 5)
            EmulatorCore.setJoystick(connected: false, buttons: [])
            let bios = try core.readMemory(address: 0xffff0, count: 16)
            #expect(bios.count == 16)
            #expect(throws: EmulatorError.self) {
                _ = try core.readMemory(address: 0xffff_fff0, count: 64)
            }
        }

        @Test(arguments: CoreKind.allCases) func cdDriveQueries(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base, kind: kind)
            core.run(frames: 2)
            #expect((core.cdDrive != nil) == CoreCatalog(kind).hasCDDrive)
            if let drive = core.cdDrive {
                #expect((0...3).contains(drive))
                #expect(core.cdPath == nil)
                #expect(throws: EmulatorError.self) {
                    try core.setCD(url: base.appending(path: "missing.iso"))
                }
            }
        }

        /// The PC-9801 core's answers where its machine differs: two hard
        /// disk units (no IDE controller: units 2 and 3 do not exist, unit 1
        /// is a hard disk, not the CD-ROM drive), no CD-ROM drive, no CPU
        /// type presets (no CPUID).
        @Test func pc9801HardwareAnswers() throws {
            #expect(EmulatorCore.cpuPresets(kind: .pc9801).isEmpty)
            #expect(EmulatorCore.cpuPresetSettings(0, kind: .pc9801) == nil)
            let preset = try #require(EmulatorCore.cpuPresetSettings(0, kind: .pc9821))
            #expect(EmulatorCore.cpuPreset(matching: preset, kind: .pc9801) == nil)

            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "disk.nhd")
            try EmulatorCore.createHardDisk(at: image, format: .nhd, sizeMB: 5)
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            let core = try EmulatorCore(configuration: configuration, kind: .pc9801)
            core.run(frames: 2)
            #expect(core.currentCPUPreset == nil)
            #expect(throws: EmulatorError.invalidArgument) { try core.applyCPUPreset(0) }

            try core.setHardDisk(.ide(1), url: image)
            #expect(core.hardDiskPath(.ide(1)) == image.path)
            for unit in 2...3 {
                #expect(throws: EmulatorError.invalidArgument) { try core.setHardDisk(.ide(unit), url: image) }
                #expect(core.hardDiskPath(.ide(unit)) == nil)
            }
            try core.setHardDisk(.scsi(3), url: image)
            #expect(core.hardDiskPath(.scsi(3)) == image.path)

            #expect(core.cdDrive == nil)
            #expect(core.cdPath == nil)
            #expect(core.api.pointee.cd_get(nil, 0) == NP2A_ERROR_INVALID_ARGUMENT)
            var buffer = [CChar](repeating: 0x41, count: 16)
            #expect(buffer.withUnsafeMutableBufferPointer { core.api.pointee.cd_get($0.baseAddress, $0.count) }
                    == NP2A_ERROR_STATE)
            #expect(buffer[0] == 0)
            #expect(throws: EmulatorError.invalidState) { try core.setCD(url: image) }
        }
    }
}
