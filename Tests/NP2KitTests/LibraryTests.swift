//
// LibraryTests.swift: files, bookmarks and the settings model.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

struct LibraryTests {
    static func temporaryDirectory() throws -> URL {
        let url = FileManager.default.temporaryDirectory
            .appendingPathComponent("np2a-library-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    @Test func imageKinds() {
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/Game.D88")) == .floppy)
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/boot.hdm")) == .floppy)
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/disk.hdi")) == .hardDisk)
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/disk.nhd")) == .hardDisk)
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/disc.cue")) == .cdrom)
        #expect(DiskImageKind.detect(URL(fileURLWithPath: "/x/readme.txt")) == nil)
        let all = DiskImageKind.allCases.flatMap(\.fileExtensions)
        #expect(Set(all).count == all.count, "an extension belongs to one kind")
        let formats = DiskImageKind.hardDiskExtensions
        #expect(formats.filter { DiskSlot.ide(0).acceptsHardDisk(fileExtension: $0) } == ["thd", "nhd", "hdi", "slh", "vhd"])
        #expect(formats.filter { DiskSlot.scsi(0).acceptsHardDisk(fileExtension: $0) } == ["nhd", "hdi", "hdd", "hdn", "hds", "vhd"])
        #expect(DiskSlot.scsi(0).acceptsHardDisk(fileExtension: "HDD"))
        let images = ["virtual98.HDD", "system.thd", "extra.thd", "data.nhd"].map { URL(fileURLWithPath: $0) }
        #expect(DiskSlot.assign(images, to: [.ide(0), .scsi(0), .scsi(1)]) == [.scsi(0), .ide(0), nil, .scsi(1)])
        let mixed = ["data.nhd", "system.thd", "extra.hdd"].map { URL(fileURLWithPath: $0) }
        #expect(DiskSlot.assign(mixed, to: [.ide(0), .scsi(0)]) == [.scsi(0), .ide(0), nil])
        #expect(DiskSlot.assign(mixed, to: [.ide(0), .ide(2), .scsi(0)]) == [.ide(0), .ide(2), .scsi(0)])
        #expect(DiskSlot.assign(mixed, to: [.ide(0)]) == [.ide(0), nil, nil])
    }

    @Test func interruptedWritePreservesPreviousFile() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let url = base.appending(path: "前回の状態.np2s")
        let original = Data("previous".utf8)
        try original.write(to: url)
        var partial: URL?
        #expect(throws: EmulatorError.io) {
            try EmulatorCore.writeAtomically(to: url) { target in
                partial = target
                try Data("partial".utf8).write(to: target)
                throw EmulatorError.io
            }
        }
        let discarded = try #require(partial)
        #expect(!FileManager.default.fileExists(atPath: discarded.path))
        #expect(try Data(contentsOf: url) == original)
        let replacement = Data("complete".utf8)
        try EmulatorCore.writeAtomically(to: url) { try replacement.write(to: $0) }
        #expect(try Data(contentsOf: url) == replacement)
    }

    @Test func romLengthsAreCheckedWithoutReadingImageContents() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let library = EmulatorLibrary(baseDirectory: base)
        try library.prepare()
        let files = [
            ("bios.rom", 0x18000), ("sound.rom", 0x4000), ("sound86.rom", 0x4000),
            ("bank0.bin", 0x8000), ("pci.rom", 0x8000), ("gpib.rom", 0x2000),
            ("ide.rom", 0x2000), ("d8000.rom", 0x2000), ("bank3.bin", 0x2000),
            ("bios9821.rom", 0x2000), ("scsi.rom", 1), ("FONT.ROM", 0x46800),
            ("FONT.BMP", 2048 * 256), ("PC88.FNT", 0x1800), ("KANJI1.ROM", 0x20000),
            ("KANJI2.ROM", 0x20000)
        ]
        let rhythm = library.romsDirectory.appending(path: "2608_bd.wav")
        try Data().write(to: rhythm)
        for delta in [-1, 0, 1] {
            for (name, count) in files {
                try Data(count: count + delta).write(to: library.romsDirectory.appending(path: name))
            }
            let status = library.romStatus()
            for (name, count) in files {
                let file = try #require(status.first { $0.name.lowercased() == name.lowercased() })
                #expect(file.isPresent)
                #expect(file.byteCount == count + delta)
                #expect(file.minimumByteCount == count)
                #expect(file.isTooSmall == (delta < 0))
            }
            #expect(status.filter { $0.isTooSmall }.count == (delta < 0 ? files.count : 0))
        }
        // On a case-sensitive volume the first spelling can be short.
        try Data([0]).write(to: library.romsDirectory.appending(path: "FONT.ROM"))
        try Data(count: 0x46800).write(to: library.romsDirectory.appending(path: "font.rom"))
        #expect(library.romStatus().first { $0.name == "font.rom" }?.isTooSmall == false)
    }

    @Test(arguments: CoreKind.allCases) func libraryLayoutAndROMStatus(kind: CoreKind) throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let library = EmulatorLibrary(baseDirectory: base)
        try library.prepare()
        #expect(FileManager.default.fileExists(atPath: library.romsDirectory.appending(path: "README.txt").path))
        #expect(library.romStatus().allSatisfy { !$0.isPresent })
        try Data([0]).write(to: library.romsDirectory.appending(path: "font.rom"))
        for name in ["bank0.bin", "d8000.rom", "sound86.rom", "KANJI2.ROM", "FONT.BMP"] {
            try Data([1]).write(to: library.romsDirectory.appending(path: name))
        }
        try FileManager.default.createDirectory(at: library.romsDirectory.appending(path: "bios.rom"),
                                                withIntermediateDirectories: false)
        let status = library.romStatus()
        let found = status.filter(\.isPresent)
        #expect(Set(found.compactMap(\.setting)) == Set(["PCI_ROM", "IDE_BIOS", "SND_ROM", "FONT_ROM"]))
        #expect(found.filter { $0.setting == "FONT_ROM" }.count == 3)
        #expect(status.filter { $0.setting == nil }.map(\.name).allSatisfy { $0.hasSuffix(".wav") })
        #expect(status.first { $0.name == "font.rom" }?.isPresent == true)
        #expect(status.first { $0.name == "bios.rom" }?.isPresent == false)
        let configuration = library.configuration(for: kind)
        #expect(configuration.romDirectory == library.romsDirectory)
        #expect(configuration.initialSettings.isEmpty, "no np2a.ini, nothing to take")
        // Each machine type has its own slots and resume file; the PC-9821
        // machine's keep the names NP2A always used.
        let suffix = kind == .pc9821 ? "" : ".pc9801"
        #expect(library.stateURL(slot: 3, kind: kind).lastPathComponent == "slot3\(suffix).np2s")
        #expect(library.stateURL(slot: 3, kind: kind).deletingLastPathComponent() == library.statesDirectory)
        #expect(library.resumeFile(kind: kind).url.lastPathComponent == "resume\(suffix).np2s")
        #expect(library.resumeFile(kind: kind).recordURL.lastPathComponent == "resume\(suffix).json")
        #expect(library.resumeFile(kind: kind).kind == kind)
        #expect(library.stateDate(slot: 3, kind: kind) == nil)
        try Data([1]).write(to: library.stateURL(slot: 3, kind: kind))
        #expect(library.stateDate(slot: 3, kind: kind) != nil)
        let other: CoreKind = kind == .pc9821 ? .pc9801 : .pc9821
        #expect(library.stateDate(slot: 3, kind: other) == nil, "the other machine type's slot is its own")
    }

    /// The mounted images and the file and folder bookmarks are per machine
    /// type, the recent images shared: the PC-9821 machine keeps the keys
    /// NP2A always used, the PC-9801 machine's add ".pc9801". Each change
    /// writes the key it changes, and nothing else.
    @MainActor
    @Test func bookmarksPerMachineType() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let images = (0..<3).map { base.appending(path: "disk\($0).hdm") }
        for url in images {
            try Data(count: 16).write(to: url)
        }
        let font = base.appending(path: "font.bmp")
        try Data(count: 16).write(to: font)
        let folder = base.appending(path: "Shared", directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)

        let defaults = RecordingPreferenceStore()
        let pc9821 = BookmarkStore(defaults: defaults, machine: .pc9821)
        pc9821.setMounted(images[0], slot: .floppy(0), kind: .floppy)
        pc9821.setFile(font, name: "fontFile")
        pc9821.setFolder(folder, name: "sharedFolder")
        pc9821.endAllAccess()
        #expect(Set(defaults.values.keys) == ["NP2A.mountedImages", "NP2A.file.fontFile",
                                               "NP2A.file.folder.sharedFolder.readWrite",
                                               "NP2A.file.folder.sharedFolder.readOnly",
                                               "NP2A.file.folder.sharedFolder.path"])
        let before = defaults.values

        defaults.writes.removeAll()
        let pc9801 = BookmarkStore(defaults: defaults, machine: .pc9801)
        #expect(pc9801.mounted.isEmpty, "the PC-9801 machine has no floppy of the PC-9821 one")
        #expect(pc9801.restoreFile(name: "fontFile") == nil)
        #expect(pc9801.folderPath(name: "sharedFolder") == nil)
        #expect(pc9801.restoreMounted().isEmpty)
        pc9801.setMounted(images[1], slot: .floppy(0), kind: .floppy)
        #expect(Set(defaults.writes) == ["NP2A.mountedImages.pc9801"])
        // The font file's bookmark is copied once, at the first use; the
        // shared folder's never (EmulatorLibrary.firstUseKeys).
        #expect(pc9801.copyFile(name: "fontFile", from: .pc9821))
        #expect(!pc9801.copyFile(name: "fontFile", from: .pc9821), "only while it has none")
        #expect(pc9801.restoreFile(name: "fontFile")?.lastPathComponent == "font.bmp")
        #expect(pc9801.folderPath(name: "sharedFolder") == nil)
        pc9801.addRecent(images[2], kind: .floppy)
        pc9801.endAllAccess()
        #expect(Set(defaults.writes) == ["NP2A.mountedImages.pc9801", "NP2A.file.fontFile.pc9801",
                                         "NP2A.recentImages"])
        // The PC-9801 machine's own font file and shared folder: keys of its
        // own, each the PC-9821 machine's with ".pc9801" at the end.
        let font98 = base.appending(path: "font98.bmp")
        try Data(count: 16).write(to: font98)
        let folder98 = base.appending(path: "Shared98", directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: folder98, withIntermediateDirectories: true)
        defaults.writes.removeAll()
        pc9801.setFile(font98, name: "fontFile")
        pc9801.setFolder(folder98, name: "sharedFolder")
        #expect(Set(defaults.writes) == ["NP2A.file.fontFile.pc9801",
                                         "NP2A.file.folder.sharedFolder.readWrite.pc9801",
                                         "NP2A.file.folder.sharedFolder.readOnly.pc9801",
                                         "NP2A.file.folder.sharedFolder.path.pc9801"])
        #expect(pc9801.restoreFile(name: "fontFile")?.lastPathComponent == "font98.bmp")
        #expect(pc9801.folderPath(name: "sharedFolder").map { $0.hasSuffix("/Shared98") || $0.hasSuffix("/Shared98/") } == true)
        #expect(pc9801.accessFolder(name: "sharedFolder", mode: .readOnly)?.lastPathComponent == "Shared98")
        pc9801.endAllAccess()
        // The PC-9821 machine's keys are as they were, and still its own.
        for (key, value) in before {
            if let data = value as? Data {
                #expect(defaults.values[key] as? Data == data, "\(key)")
            } else {
                #expect(defaults.values[key] as? String == value as? String, "\(key)")
            }
        }
        let back = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(back.restoreFile(name: "fontFile")?.lastPathComponent == "font.bmp")
        #expect(back.folderPath(name: "sharedFolder").map { $0.hasSuffix("/Shared") || $0.hasSuffix("/Shared/") } == true)
        back.endAllAccess()

        // Switching: the mounted images of the other machine type, the same
        // recent images.
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(store.mountedBookmark(.floppy(0))?.name == "disk0.hdm")
        store.setMachine(.pc9801)
        #expect(store.machine == .pc9801)
        #expect(store.mountedBookmark(.floppy(0))?.name == "disk1.hdm")
        #expect(store.recents.first?.name == "disk2.hdm")
        store.setMachine(.pc9821)
        #expect(store.mountedBookmark(.floppy(0))?.name == "disk0.hdm")
        #expect(store.recents.first?.name == "disk2.hdm")
        store.endAllAccess()
    }

    @MainActor
    @Test func writeProtectionFollowsTheMount() async throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let first = base.appending(path: "first.hdm")
        let second = base.appending(path: "second.hdm")
        try TestDisks.writeBootFloppy(to: first)
        try TestDisks.writeBootFloppy(to: second)
        let defaults = MemoryPreferenceStore()
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        defer { store.endAllAccess() }
        try await store.replaceMount(first, slot: .floppy(0), kind: .floppy, readOnly: true) {}
        #expect(store.mountedBookmark(.floppy(0))?.isWriteProtected == true)
        #expect(store.recents.first?.isWriteProtected == false)
        await #expect(throws: EmulatorError.io) {
            try await store.replaceMount(second, slot: .floppy(0), kind: .floppy) { throw EmulatorError.io }
        }
        #expect(store.recents.map(\.name) == ["first.hdm"])
        store.setMachine(.pc9801)
        store.setMounted(first, slot: .floppy(0), kind: .floppy)
        #expect(store.mountedBookmark(.floppy(0))?.isWriteProtected == false)
        let fresh = BookmarkStore(defaults: defaults, machine: .pc9821)
        defer { fresh.endAllAccess() }
        #expect(fresh.restoreMounted()[.floppy(0)]?.lastPathComponent == "first.hdm")
        #expect(fresh.mountedBookmark(.floppy(0))?.isWriteProtected == true)
        fresh.setWriteProtection(false, drive: 0)
        store.setMachine(.pc9821)
        #expect(store.mountedBookmark(.floppy(0))?.isWriteProtected == false)
    }

    @MainActor
    @Test func diskCreationProtectsMountedImages() async throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let disk = base.appending(path: "データ.hdm")
        let alias = base.appending(path: "Link.hdm")
        let other = base.appending(path: "other.hdm")
        try TestDisks.writeBootFloppy(to: disk)
        try FileManager.default.linkItem(at: disk, to: alias)
        try TestDisks.writeBootFloppy(to: other)
        let store = BookmarkStore(defaults: MemoryPreferenceStore(), machine: .pc9821)
        let session = EmulatorSession()
        store.setMounted(disk, slot: .floppy(0), kind: .floppy)
        #expect(try await store.wouldReplaceMountedImage(disk, in: session))
        #expect(try await store.wouldReplaceMountedImage(alias, in: session))
        #expect(try await !store.wouldReplaceMountedImage(other, in: session))
        store.setMounted(nil, slot: .floppy(0), kind: .floppy)
        #expect(try await !store.wouldReplaceMountedImage(disk, in: session))
    }

    @MainActor
    @Test func sharedSoundFontChoice() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let font = base.appending(path: "音源.sf2")
        let data = GeneratedSoundFont.data(name: "Shared")
        try data.write(to: font)
        let defaults = MemoryPreferenceStore()
        let store = SoundFontStore(defaults: defaults)
        #expect(store.source == .standard && store.path.isEmpty && !store.isChosen)
        store.adopt(font, accessStarted: false)
        store.adopt(font, accessStarted: false)
        #expect(store.fileName == font.lastPathComponent && store.fileSize == UInt64(data.count))
        store.endAccess()
        let fresh = SoundFontStore(defaults: defaults)
        #expect(fresh.path == font.path(percentEncoded: false) && fresh.isChosen)
        _ = fresh.restoreAccess()
        fresh.remember(path: fresh.path)
        #expect(defaults.data(forKey: "NP2A.soundFont.bookmark") != nil)
        let imported = base.appending(path: "other.sf2").path
        fresh.remember(path: imported)
        #expect(fresh.path == imported && !fresh.hasAccess && fresh.fileSize == nil)
        #expect(defaults.data(forKey: "NP2A.soundFont.bookmark") == nil)
        #expect(SoundFontStore(defaults: defaults).path == imported)
        fresh.adopt(font, accessStarted: false)
        fresh.remove()
        #expect(!fresh.isChosen && !fresh.hasAccess && fresh.fileSize == nil)
        #expect(defaults.data(forKey: "NP2A.soundFont.bookmark") == nil)
        #expect(Set(defaults.values.keys) == ["NP2A.soundFont.source"])
        let cleared = SoundFontStore(defaults: defaults)
        #expect(cleared.source == .custom && cleared.path.isEmpty)
    }

    @MainActor
    @Test func bookmarksSurviveReload() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let suite = "np2a-tests-\(UUID().uuidString)"
        let defaults = try #require(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }

        let images = (0..<12).map { base.appending(path: "disk\($0).d88") }
        for url in images {
            try Data(count: 16).write(to: url)
        }
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        for url in images {
            store.addRecent(url, kind: .floppy)
        }
        #expect(store.recents.count == BookmarkStore.maxRecents)
        #expect(store.recents.first?.name == "disk11.d88")
        store.addRecent(images[5], kind: .floppy)
        #expect(store.recents.first?.name == "disk5.d88")
        #expect(store.recents.filter { $0.name == "disk5.d88" }.count == 1)

        store.setMounted(images[0], slot: .floppy(0), kind: .floppy)
        store.setMounted(images[1], slot: .hardDisk(.ide(0)), kind: .hardDisk)
        store.setMounted(images[2], slot: .cdrom, kind: .cdrom)

        let reloaded = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(reloaded.recents.map(\.name) == store.recents.map(\.name))
        let restored = reloaded.restoreMounted()
        #expect(restored[.floppy(0)]?.lastPathComponent == "disk0.d88")
        #expect(restored[.hardDisk(.ide(0))]?.lastPathComponent == "disk1.d88")
        #expect(restored[.cdrom]?.lastPathComponent == "disk2.d88")
        reloaded.endAllAccess()

        // A deleted image is dropped when opened.
        let recent = try #require(reloaded.recents.first { $0.name == "disk11.d88" })
        try FileManager.default.removeItem(at: images[11])
        #expect(reloaded.open(recent, for: .floppy(1)) == nil)
        #expect(!reloaded.recents.contains { $0.name == "disk11.d88" })

        reloaded.setMounted(nil, slot: .cdrom, kind: .cdrom)
        #expect(reloaded.mountedBookmark(.cdrom) == nil)
        #expect(BookmarkStore.isWritable(images[0]))
    }

    /// A configured hard disk image that moved or was deleted keeps its
    /// slot's bookmark and the path it was chosen at (np2a.ini's path), so
    /// that NP2A can tell it from a path it never had access to; a floppy
    /// that is gone is forgotten.
    @MainActor
    @Test func mountedHardDiskKeepsItsPath() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let suite = "np2a-tests-\(UUID().uuidString)"
        let defaults = try #require(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let moved = base.appending(path: "moved.hdi")
        let deleted = base.appending(path: "deleted.nhd")
        let floppy = base.appending(path: "gone.d88")
        let movedFloppy = base.appending(path: "moved.hdm")
        for url in [moved, deleted, floppy, movedFloppy] {
            try Data(count: 16).write(to: url)
        }
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        store.setMounted(moved, slot: .hardDisk(.ide(0)), kind: .hardDisk)
        store.setMounted(deleted, slot: .hardDisk(.scsi(1)), kind: .hardDisk)
        store.setMounted(floppy, slot: .floppy(0), kind: .floppy)
        store.setMounted(movedFloppy, slot: .floppy(1), kind: .floppy, readOnly: true)
        let destination = base.appending(path: "elsewhere.hdi")
        try FileManager.default.moveItem(at: moved, to: destination)
        try FileManager.default.removeItem(at: deleted)
        try FileManager.default.removeItem(at: floppy)
        let floppyDestination = base.appending(path: "elsewhere.hdm")
        try FileManager.default.moveItem(at: movedFloppy, to: floppyDestination)

        let reloaded = BookmarkStore(defaults: defaults, machine: .pc9821)
        let restored = reloaded.restoreMounted()
        defer { reloaded.endAllAccess() }
        #expect(restored[.hardDisk(.ide(0))]?.lastPathComponent == "elsewhere.hdi", "the bookmark follows the file")
        #expect(reloaded.mountedBookmark(.hardDisk(.ide(0)))?.path == moved.path)
        #expect(restored[.hardDisk(.scsi(1))] == nil)
        #expect(reloaded.mountedBookmark(.hardDisk(.scsi(1)))?.path == deleted.path)
        #expect(reloaded.mountedBookmark(.floppy(0)) == nil)
        // A floppy's bookmark follows the file, as before.
        #expect(restored[.floppy(1)]?.lastPathComponent == "elsewhere.hdm")
        #expect(reloaded.mountedBookmark(.floppy(1))?.isWriteProtected == true)
        #expect(reloaded.mountedBookmark(.floppy(1)).map { URL(fileURLWithPath: $0.path).lastPathComponent }
                == floppyDestination.lastPathComponent)
        // Kept across another launch too.
        #expect(BookmarkStore(defaults: defaults, machine: .pc9821).mountedBookmark(.hardDisk(.scsi(1)))?.path == deleted.path)
        reloaded.setMounted(nil, slot: .hardDisk(.scsi(1)), kind: .hardDisk)
        #expect(reloaded.mountedBookmark(.hardDisk(.scsi(1))) == nil)
    }

    /// The folder the open panel starts in to choose an image again: the
    /// image's, or the nearest one above it that is there.
    @Test func panelFolder() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let folder = base.appending(path: "disks", directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try Data(count: 1).write(to: base.appending(path: "file"))
        #expect(BookmarkStore.panelFolder(for: folder.appending(path: "gone.hdi").path).path == folder.path)
        #expect(BookmarkStore.panelFolder(for: folder.appending(path: "a/b/gone.hdi").path).path == folder.path)
        #expect(BookmarkStore.panelFolder(for: base.appending(path: "file/gone.hdi").path).path == base.path,
                "a file is no folder")
        #expect(BookmarkStore.panelFolder(for: "/gone.hdi").path == "/")
    }

    /// The Advanced pane edits some typed settings (the clock multiplier,
    /// the memory size) by key: the generic accessors reach their
    /// properties, and a change shows up as a change of that key.
    @Test func typedKeysByName() {
        var settings = MachineSettings(kind: .pc9821)
        settings.multiplier = 20
        settings.memoryMB = 32
        #expect(settings[number: "clk_mult"] == 20)
        #expect(settings[number: "ExMemory"] == 32)
        let before = settings
        settings[number: "clk_mult"] = 8
        settings[number: "ExMemory"] = 64
        #expect(settings.multiplier == 8)
        #expect(settings.memoryMB == 64)
        #expect(settings[value: "clk_mult"] == "8")
        #expect(settings.changes(from: before).map(\.key) == ["ExMemory", "clk_mult"])
        settings[bool: "GAMEPORT"] = !settings.gamePort
        #expect(settings[bool: "GAMEPORT"] == settings.gamePort)
        #expect(settings.changes(from: before).map(\.key).contains("GAMEPORT"))
    }

    /// A file the core reads by path (the font file) is remembered across
    /// launches, forgotten on request, and dropped once it is gone.
    @MainActor
    @Test func fileBookmarks() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let suite = "np2a-tests-\(UUID().uuidString)"
        let defaults = try #require(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let font = base.appending(path: "font.bmp")
        try Data(count: 16).write(to: font)

        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(store.restoreFile(name: "font") == nil)
        store.setFile(font, name: "font")
        let reloaded = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(reloaded.restoreFile(name: "font")?.lastPathComponent == "font.bmp")
        #expect(reloaded.restoreFile(name: "other") == nil)

        reloaded.setFile(nil, name: "font")
        #expect(BookmarkStore(defaults: defaults, machine: .pc9821).restoreFile(name: "font") == nil)

        store.setFile(font, name: "font")
        try FileManager.default.removeItem(at: font)
        let afterDeletion = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(afterDeletion.restoreFile(name: "font") == nil)
        store.endAllAccess()
        reloaded.endAllAccess()
        afterDeletion.endAllAccess()
    }

    /// A folder the core opens by path (the shared folder) is remembered
    /// with read-only and read-write bookmarks: access follows the mode asked
    /// for, a moved folder is found at its new path, and a deleted one is
    /// forgotten.
    @MainActor
    @Test func folderBookmarks() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let suite = "np2a-tests-\(UUID().uuidString)"
        let defaults = try #require(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let fm = FileManager.default
        let folder = base.appending(path: "Shared", directoryHint: .isDirectory)
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)

        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(store.folderPath(name: "shared") == nil)
        #expect(store.accessFolder(name: "shared", mode: .readOnly) == nil)
        store.setFolder(folder, name: "shared")
        #expect(store.folderPath(name: "shared") == folder.path(percentEncoded: false))

        let reloaded = BookmarkStore(defaults: defaults, machine: .pc9821)
        let readOnly = reloaded.accessFolder(name: "shared", mode: .readOnly)
        #expect(readOnly?.standardizedFileURL.path(percentEncoded: false) == folder.standardizedFileURL.path(percentEncoded: false))
        #expect(reloaded.folderAccessMode(name: "shared") == .readOnly)
        let readWrite = reloaded.accessFolder(name: "shared", mode: .readWrite)
        #expect(readWrite?.lastPathComponent == "Shared")
        #expect(reloaded.folderAccessMode(name: "shared") == .readWrite)
        reloaded.endFolderAccess(name: "shared")
        #expect(reloaded.folderAccessMode(name: "shared") == nil)

        // Moved: found at the new path, which is remembered.
        let moved = base.appending(path: "Moved", directoryHint: .isDirectory)
        try fm.moveItem(at: folder, to: moved)
        let afterMove = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(afterMove.accessFolder(name: "shared", mode: .readWrite)?.lastPathComponent == "Moved")
        #expect(afterMove.folderPath(name: "shared").map { $0.hasSuffix("/Moved") || $0.hasSuffix("/Moved/") } == true)
        afterMove.endAllAccess()
        #expect(afterMove.folderAccessMode(name: "shared") == nil)

        // Deleted: forgotten.
        try fm.removeItem(at: moved)
        let afterDeletion = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(afterDeletion.accessFolder(name: "shared", mode: .readOnly) == nil)
        #expect(afterDeletion.folderPath(name: "shared") == nil)

        // Forgetting on request.
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        store.setFolder(folder, name: "shared")
        store.setFolder(nil, name: "shared")
        #expect(BookmarkStore(defaults: defaults, machine: .pc9821).accessFolder(name: "shared", mode: .readOnly) == nil)
        store.endAllAccess()
        reloaded.endAllAccess()
    }

    @Test func machineSettingsParseAndFormat() {
        let values = [
            "pc_model": "VM", "clk_base": "1996800", "clk_mult": "8", "ExMemory": "3", "FPU_TYPE": "1",
            "SNDboard": "14", "volume_F": "100", "BEEP_vol": "3", "SampleHz": "48000", "Latencys": "250",
            "USEFMGEN": "true", "skipline": "false", "skplight": "128", "LCD_MODE": "0", "GAMEPORT": "true",
            "IDE1TYPE": "1", "IDE2TYPE": "0", "IDE3TYPE": "2", "IDE4TYPE": "0",
        ]
        let settings = MachineSettings(values: values, kind: .pc9821)
        #expect(settings.model == .vm)
        #expect(settings.baseClock == .mhz2_0)
        #expect(settings.multiplier == 8)
        #expect(abs(settings.cpuMHz - 15.9744) < 0.0001)
        #expect(settings.memoryMB == 3)
        #expect(settings.fpu == .dosBox)
        #expect(settings.soundBoardID == 0x14)
        #expect(settings.useFMGen == true)
        #expect(settings.ideTypes == [.hardDisk, .none, .cdrom, .none])
        #expect(MachineSettings(values: settings.values, kind: .pc9821) == settings)
        #expect(settings.values["SNDboard"] == "14")

        var changed = settings
        changed.multiplier = 16
        changed.skipLine = true
        let changes = changed.changes(from: settings)
        #expect(changes.map(\.key) == ["clk_mult", "skipline"])
        #expect(changes.map(\.value) == ["16", "true"])

        // Every key it edits in a machine type is a core setting of that
        // machine type in this build (USEFMGEN only with fmgen; the IDE types
        // and the game port only in the PC-9821 machine).
        for kind in CoreKind.allCases {
            let catalog = CoreCatalog(kind)
            for key in catalog.machineSettingsKeys {
                #expect(catalog.has(key), "\(kind) \(key)")
            }
            #expect(catalog.machineSettingsKeys.contains("USEFMGEN") == catalog.hasFeature(.fmgen))
            #expect(catalog.machineSettingsKeys.contains("IDE1TYPE") == (kind == .pc9821))
            #expect(catalog.machineSettingsKeys.contains("GAMEPORT") == (kind == .pc9821))

            // Malformed values keep the defaults.
            let fallback = MachineSettings(values: ["clk_base": "123", "pc_model": "PC-88"], kind: kind)
            #expect(fallback.baseClock == MachineSettings(kind: kind).baseClock)
            #expect(fallback.model == .vx)

            // The defaults are the core's, and only its keys are written.
            #expect(MachineSettings(kind: kind) == catalog.defaults)
            #expect(MachineSettings(values: [:], kind: kind) == catalog.defaults)
            for (key, value) in catalog.defaults.values {
                let core = catalog.defaultValue(key)
                #expect(core != nil, "\(kind) \(key)")
                #expect(MachineSettings(values: [key: core ?? ""], kind: kind).values[key] == value, "\(kind) \(key)")
            }
            #expect(catalog.defaults.values.count == catalog.machineSettingsKeys.count)
            #expect(Set(catalog.defaults.values.keys) == Set(catalog.machineSettingsKeys))
        }
        #expect(MachineSettings(kind: .pc9821).memoryMB != MachineSettings(kind: .pc9801).memoryMB)
        #expect(MachineSettings(kind: .pc9801).memoryMB == 13)

        // Restoring keys returns them, and only them, to the defaults; values
        // are compared as this type formats them ("04" is "4").
        #expect(settings.keysDifferingFromDefaults(["SNDboard", "pc_model"]) == ["SNDboard", "pc_model"])
        let restored = settings.restoringDefaults(of: ["SNDboard", "pc_model"])
        #expect(restored.keysDifferingFromDefaults(["SNDboard", "pc_model"]).isEmpty)
        #expect(restored.changes(from: settings).map(\.key) == ["SNDboard", "pc_model"])
        #expect(MachineSettings(values: ["SNDboard": "04"], kind: .pc9821).keysDifferingFromDefaults(["SNDboard"])
                == MachineSettings(values: ["SNDboard": "4"], kind: .pc9821).keysDifferingFromDefaults(["SNDboard"]))

        // The lists offered (memory, multiplier: NP2kai for Windows; every
        // sample rate the core takes) and the FPU types this build includes.
        #expect(CoreCatalog(.pc9821).memoryChoices.suffix(2) == [512, 1024])
        #expect(MachineSettings.multiplierChoices.count == 47)
        for kind in CoreKind.allCases {
            #expect(MachineSettings.sampleRateChoices == CoreCatalog(kind).info("SampleHz")?.choices.map(UInt32.init))
        }
        #expect(FPUType.available == [.softFloat])
        #expect(MachineSettings(kind: .pc9821).fpu.isAvailable)
        #expect(SoundBoard.all.contains { $0.id == 0x42 } && SoundBoard.all.contains { $0.id == 0x46 })
        #expect(Set(SoundBoard.all.map(\.id)).count == SoundBoard.all.count)
    }

    /// AppPreferences: one table of defaults, used when nothing is stored and
    /// by Restore Defaults, which restores the given preferences only. Uses a
    /// store in memory, never UserDefaults.
    @MainActor
    @Test func appPreferencesDefaultsAndRestore() {
        let defaults = AppPreferences.defaults
        func changeAll(_ p: AppPreferences) {
            p.filter = .nearest
            p.aspect = .fourByThree
            p.integerScalingInFullScreen = true
            p.volume = 0.25
            p.isMuted = true
            p.pauseWhenInactive = true
            p.pauseWhenMinimized = false
            p.keyboardLayout = .iso
            p.conversionKeys = .commandKeys
            p.mouseSpeed = 2
            p.clickToCapture = false
            p.seamlessMouse = true
            p.gamepadMode = .keys
            p.remountFloppies = false
            p.showsStatusBar = false
            p.muteWhenInactive = true
            p.confirmReset = false
            p.f12Key = .mouseCapture
            p.swapPageKeys = true
            p.wheelAction = .volume
            p.modifiedWheelAction = .rollKeys
            p.doNotSaveSettings = true
            p.largeHardDisks = true
            p.resume = true
            p.gamepadButtons = GamepadButtonMapping(rawValue: "01 02 02 01")!
            p.gamepadDPad = false
            p.machineMode = .pc9801
            p.rsBackend = .portable
        }

        let store = MemoryPreferenceStore()
        let fresh = AppPreferences(store: store)
        #expect(fresh.values == defaults)
        #expect(fresh.isAtDefaults(AppPreferences.Key.allCases))
        #expect(store.values.isEmpty, "reading stores nothing")

        changeAll(fresh)
        for key in AppPreferences.Key.allCases {
            #expect(fresh.values.stored(key) != defaults.stored(key), "\(key) not changed")
        }
        // Check the stored keys and raw values.
        #expect(Set(store.values.keys) == Set(AppPreferences.Key.allCases.map { "NP2A." + $0.rawValue }))
        #expect(store.values["NP2A.muted"] as? Bool == true)
        #expect(store.values["NP2A.filter"] as? String == ScreenFilter.nearest.rawValue)
        #expect(store.values["NP2A.volume"] as? Double == 0.25)
        #expect(AppPreferences(store: store).values == fresh.values)

        // Each pane restores its preferences and no others, and saves them.
        for pane in SettingsPane.allCases {
            let paneStore = MemoryPreferenceStore()
            let preferences = AppPreferences(store: paneStore)
            changeAll(preferences)
            #expect(preferences.isAtDefaults(pane.preferenceKeys) == pane.preferenceKeys.isEmpty)
            preferences.restoreDefaults(pane.preferenceKeys)
            #expect(preferences.isAtDefaults(pane.preferenceKeys), "\(pane)")
            for key in AppPreferences.Key.allCases where !pane.preferenceKeys.contains(key) {
                #expect(preferences.values.stored(key) != defaults.stored(key), "\(pane) restored \(key)")
            }
            #expect(AppPreferences(store: paneStore).values == preferences.values, "\(pane)")
        }

        fresh.restoreDefaults(AppPreferences.Key.allCases)
        #expect(fresh.values == defaults)
        #expect(AppPreferences(store: store).values == defaults)

        // A value it does not know reads as the default.
        store.set("bogus", forKey: "NP2A.filter")
        #expect(AppPreferences(store: store).filter == defaults.filter)
    }

    @Test func bootFloppyImage() {
        let image = TestDisks.bootFloppy()
        #expect(image.count == 1_261_568)
        #expect(image[0] == 0xfa)
        let message = Array(TestDisks.defaultMessage.utf8)
        #expect(Array(image[0x100..<(0x100 + message.count)]) == message)
        #expect(image[0x100 + message.count] == 0)
        #expect(TestDisks.messageAddress == 0xa07a8)
        #expect(TestDisks.echoAddress == 0xa08e8)
        // The tone variant programs PIT counter 1 and turns the beeper on.
        let tone = TestDisks.bootFloppy(toneDivisor: 0x0999)
        let code = Array(tone[0..<0x100])
        #expect(code.indices.contains { code[$0...].starts(with: [0xb8, 0x99, 0x09, 0xe6, 0x73]) })
        #expect(code.indices.contains { code[$0...].starts(with: [0xb0, 0x06, 0xe6, 0x37]) })
        #expect(!Array(image[0..<0x100]).indices.contains { image[$0...].starts(with: [0xe6, 0x37]) })
    }
}

/// Preferences in memory that record the key of every change (set or
/// removed), to show which keys a change writes.
final class RecordingPreferenceStore: PreferenceStore {
    private(set) var values: [String: Any] = [:]
    /// The keys set or removed, in order.
    var writes: [String] = []

    func object(forKey defaultName: String) -> Any? { values[defaultName] }
    func string(forKey defaultName: String) -> String? { values[defaultName] as? String }
    func bool(forKey defaultName: String) -> Bool { values[defaultName] as? Bool ?? false }
    func double(forKey defaultName: String) -> Double { values[defaultName] as? Double ?? 0 }
    func data(forKey defaultName: String) -> Data? { values[defaultName] as? Data }

    func set(_ value: Any?, forKey defaultName: String) {
        writes.append(defaultName)
        values[defaultName] = value
    }

    func removeObject(forKey defaultName: String) {
        writes.append(defaultName)
        values[defaultName] = nil
    }
}
