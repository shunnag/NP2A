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
    }

    @Test func libraryLayoutAndROMStatus() throws {
        let base = try Self.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let library = EmulatorLibrary(baseDirectory: base)
        try library.prepare()
        #expect(FileManager.default.fileExists(atPath: library.romsDirectory.appending(path: "README.txt").path))
        #expect(library.romStatus().allSatisfy { !$0.isPresent })
        try Data([0]).write(to: library.romsDirectory.appending(path: "font.rom"))
        let status = library.romStatus()
        #expect(status.first { $0.name == "font.rom" }?.isPresent == true)
        #expect(status.first { $0.name == "bios.rom" }?.isPresent == false)
        let configuration = library.configuration()
        #expect(configuration.romDirectory == library.romsDirectory)
        #expect(library.stateURL(slot: 3).lastPathComponent == "slot3.np2s")
        #expect(library.stateDate(slot: 3) == nil)
        try Data([1]).write(to: library.stateURL(slot: 3))
        #expect(library.stateDate(slot: 3) != nil)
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
        let store = BookmarkStore(defaults: defaults)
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

        let reloaded = BookmarkStore(defaults: defaults)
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

    @Test func machineSettingsParseAndFormat() {
        let values = [
            "pc_model": "VM", "clk_base": "1996800", "clk_mult": "8", "ExMemory": "3", "FPU_TYPE": "1",
            "SNDboard": "14", "volume_F": "100", "BEEP_vol": "3", "SampleHz": "48000", "Latencys": "250",
            "USEFMGEN": "true", "skipline": "false", "skplight": "128", "LCD_MODE": "0", "GAMEPORT": "true",
            "IDE1TYPE": "1", "IDE2TYPE": "0", "IDE3TYPE": "2", "IDE4TYPE": "0",
        ]
        let settings = MachineSettings(values: values)
        #expect(settings.model == .vm)
        #expect(settings.baseClock == .mhz2_0)
        #expect(settings.multiplier == 8)
        #expect(abs(settings.cpuMHz - 15.9744) < 0.0001)
        #expect(settings.memoryMB == 3)
        #expect(settings.fpu == .dosBox)
        #expect(settings.soundBoardID == 0x14)
        #expect(settings.useFMGen == true)
        #expect(settings.ideTypes == [.hardDisk, .none, .cdrom, .none])
        #expect(MachineSettings(values: settings.values) == settings)
        #expect(settings.values["SNDboard"] == "14")

        var changed = settings
        changed.multiplier = 16
        changed.skipLine = true
        let changes = changed.changes(from: settings)
        #expect(changes.map(\.key) == ["clk_mult", "skipline"])
        #expect(changes.map(\.value) == ["16", "true"])

        // Malformed values keep the defaults.
        let fallback = MachineSettings(values: ["clk_base": "123", "pc_model": "PC-88"])
        #expect(fallback.baseClock == MachineSettings().baseClock)
        #expect(fallback.model == .vx)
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
