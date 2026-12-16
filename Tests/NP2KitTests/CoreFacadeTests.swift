//
// CoreFacadeTests.swift: facade additions of API version 2.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct CoreFacadeTests {
        @Test func apiVersion() {
            #expect(EmulatorCore.apiVersion == 3)
        }

        @Test func createsBlankFloppiesAndInsertsThem() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)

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

        @Test func readOnlyInsertIsReported() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            let url = base.appending(path: "ro.d88")
            try EmulatorCore.createFloppy(at: url, format: .d88_2HD)
            try core.insertFloppy(drive: 0, url: url, readOnly: true)
            core.run(frames: 120)
            let state = core.floppyState(drive: 0)
            #expect(state.isReady)
            #expect(state.isReadOnly)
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
                    // The header and the IPL sector; the image grows on use.
                    // (Upstream's own functions overflow a heap buffer here:
                    // see create_thd() in np2a_facade.c.)
                    let header = format == .thd ? 256 : 220
                    #expect(size == header + 256, "\(format): \(size) bytes")
                    let data = try Data(contentsOf: url)
                    #expect(data.count == header + 256 && data[header + 254] == 0x55 && data[header + 255] == 0xaa)
                    #expect(data.count == header + 256 && data[header] == 0xeb)
                }
            }
            #expect(throws: EmulatorError.invalidArgument) {
                try EmulatorCore.createHardDisk(at: base.appending(path: "big.thd"), format: .thd, sizeMB: 1000)
            }
            // One past the end of each range the core checks, and 0: refused,
            // and no file left behind. (NHD and HDI go up to NHD_MAXSIZE2 in
            // the core; New Disk Image's own limit is checked below, without
            // creating an image that large.)
            for (format, size) in [(NewHardDiskFormat.thd, 257), (.vhd, 513), (.nhd, 0), (.hdi, 0), (.thd, 4), (.vhd, 1)] {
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
            // The core takes every size offered (NHD_MAXSIZE2 for NHD and
            // HDI, 5-256 for THD, 2-512 for VHD).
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
            #expect(MachineSettings().ideTypes == [.hardDisk, .cdrom, .hardDisk, .hardDisk])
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
        @Test func hardDiskLampFollowsAccesses() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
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

        @Test func scsiUnitsFourToSevenStayDisconnected() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            // Upstream binds SCSI IDs 4-7 at every reset from the np2cfg
            // fields after the four SCSI paths (fontfile, biospath,
            // hdrvroot, ...). Point those settings at a valid SCSI image.
            let image = base.appending(path: "phantom.hdi")
            try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
            for key in ["fontfile", "biospath", "hdrvroot"] {
                try core.setSetting(key, to: image.path)
                #expect(core.setting(key) == image.path)
            }
            // Control: the same image on SCSI ID 0 is connected after reset.
            try core.setHardDisk(.scsi(0), url: image)
            let phantomUnits = Array(0x24...0x27)
            core.reset()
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
        @Test func optionalFeaturesMatchTheBuild() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            let sb16 = EmulatorCore.hasFeature(.soundBlaster16)
            #expect((core.setting("USEFMGEN") != nil) == EmulatorCore.hasFeature(.fmgen))
            #expect((core.setting("optsb16p") != nil) == sb16)
            // The optional keys exist, with metadata and defaults, exactly
            // in builds with their feature.
            let optional: [(key: String, present: Bool)] =
                [("USEFMGEN", EmulatorCore.hasFeature(.fmgen))] + ["optsb16p", "optsb16d", "optsb16i", "optsb16A"].map { ($0, sb16) }
            for (key, present) in optional {
                #expect(EmulatorCore.settingKeys.contains(key) == present, "\(key)")
                #expect((EmulatorCore.settingInfo(key) != nil) == present, "\(key)")
                #expect((EmulatorCore.settingDefault(key) != nil) == present, "\(key)")
            }
            let sb16Boards = SoundBoard.all.filter(\.needsSoundBlaster16)
            #expect(sb16Boards.map(\.id) == [0x41, 0x44, 0x45, 0x46, 0x43, 0x42])
            #expect(SoundBoard.available.count == SoundBoard.all.count - (sb16 ? 0 : sb16Boards.count))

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
            let crossBuildState = ProcessInfo.processInfo.environment["NP2A_TEST_SB16_STATE"]
                .map { URL(fileURLWithPath: $0) }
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

        @Test func emulatedTimeFollowsFrames() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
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
        @Test func sharedFolder() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let folder = base.appending(path: "Shared", directoryHint: .isDirectory)
            let fm = FileManager.default
            try fm.createDirectory(at: folder.appending(path: "SUBDIR"), withIntermediateDirectories: true)
            try Data("hello".utf8).write(to: folder.appending(path: "README.TXT"))
            try Data().write(to: folder.appending(path: "a long file name.text"))
            try Data().write(to: folder.appending(path: "SUBDIR/INNER.DAT"))
            do {
                let core = try BootTests.makeCore(base: base)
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
            let core = try BootTests.makeCore(base: base)
            #expect(core.setting("hdrvroot") == folder.path(percentEncoded: false))
            #expect(core.setting("hdrv_acc") == "3")
            #expect(try core.sharedFolderListing().contains("README.TXT"))
        }

        @Test func latchedKeysAreReported() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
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

        @Test func joystickAndMemoryAccess() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            EmulatorCore.setJoystick(connected: true, buttons: [.up, .button1])
            core.run(frames: 5)
            EmulatorCore.setJoystick(connected: false, buttons: [])
            let bios = try core.readMemory(address: 0xffff0, count: 16)
            #expect(bios.count == 16)
            #expect(throws: EmulatorError.self) {
                _ = try core.readMemory(address: 0xffff_fff0, count: 64)
            }
        }

        @Test func cdDriveQueries() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try BootTests.makeCore(base: base)
            core.run(frames: 2)
            if let drive = core.cdDrive {
                #expect((0...3).contains(drive))
                #expect(core.cdPath == nil)
                #expect(throws: EmulatorError.self) {
                    try core.setCD(url: base.appending(path: "missing.iso"))
                }
            }
        }
    }
}
