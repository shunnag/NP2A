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
        let store = BookmarkStore(defaults: defaults)
        store.setMounted(moved, slot: .hardDisk(.ide(0)), kind: .hardDisk)
        store.setMounted(deleted, slot: .hardDisk(.scsi(1)), kind: .hardDisk)
        store.setMounted(floppy, slot: .floppy(0), kind: .floppy)
        store.setMounted(movedFloppy, slot: .floppy(1), kind: .floppy)
        let destination = base.appending(path: "elsewhere.hdi")
        try FileManager.default.moveItem(at: moved, to: destination)
        try FileManager.default.removeItem(at: deleted)
        try FileManager.default.removeItem(at: floppy)
        let floppyDestination = base.appending(path: "elsewhere.hdm")
        try FileManager.default.moveItem(at: movedFloppy, to: floppyDestination)

        let reloaded = BookmarkStore(defaults: defaults)
        let restored = reloaded.restoreMounted()
        defer { reloaded.endAllAccess() }
        #expect(restored[.hardDisk(.ide(0))]?.lastPathComponent == "elsewhere.hdi", "the bookmark follows the file")
        #expect(reloaded.mountedBookmark(.hardDisk(.ide(0)))?.path == moved.path)
        #expect(restored[.hardDisk(.scsi(1))] == nil)
        #expect(reloaded.mountedBookmark(.hardDisk(.scsi(1)))?.path == deleted.path)
        #expect(reloaded.mountedBookmark(.floppy(0)) == nil)
        // A floppy's bookmark follows the file, as before.
        #expect(restored[.floppy(1)]?.lastPathComponent == "elsewhere.hdm")
        #expect(reloaded.mountedBookmark(.floppy(1)).map { URL(fileURLWithPath: $0.path).lastPathComponent }
                == floppyDestination.lastPathComponent)
        // Kept across another launch too.
        #expect(BookmarkStore(defaults: defaults).mountedBookmark(.hardDisk(.scsi(1)))?.path == deleted.path)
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
        var settings = MachineSettings()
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

        let store = BookmarkStore(defaults: defaults)
        #expect(store.restoreFile(name: "font") == nil)
        store.setFile(font, name: "font")
        let reloaded = BookmarkStore(defaults: defaults)
        #expect(reloaded.restoreFile(name: "font")?.lastPathComponent == "font.bmp")
        #expect(reloaded.restoreFile(name: "other") == nil)

        reloaded.setFile(nil, name: "font")
        #expect(BookmarkStore(defaults: defaults).restoreFile(name: "font") == nil)

        store.setFile(font, name: "font")
        try FileManager.default.removeItem(at: font)
        let afterDeletion = BookmarkStore(defaults: defaults)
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

        let store = BookmarkStore(defaults: defaults)
        #expect(store.folderPath(name: "shared") == nil)
        #expect(store.accessFolder(name: "shared", mode: .readOnly) == nil)
        store.setFolder(folder, name: "shared")
        #expect(store.folderPath(name: "shared") == folder.path(percentEncoded: false))

        let reloaded = BookmarkStore(defaults: defaults)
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
        let afterMove = BookmarkStore(defaults: defaults)
        #expect(afterMove.accessFolder(name: "shared", mode: .readWrite)?.lastPathComponent == "Moved")
        #expect(afterMove.folderPath(name: "shared").map { $0.hasSuffix("/Moved") || $0.hasSuffix("/Moved/") } == true)
        afterMove.endAllAccess()
        #expect(afterMove.folderAccessMode(name: "shared") == nil)

        // Deleted: forgotten.
        try fm.removeItem(at: moved)
        let afterDeletion = BookmarkStore(defaults: defaults)
        #expect(afterDeletion.accessFolder(name: "shared", mode: .readOnly) == nil)
        #expect(afterDeletion.folderPath(name: "shared") == nil)

        // Forgetting on request.
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        store.setFolder(folder, name: "shared")
        store.setFolder(nil, name: "shared")
        #expect(BookmarkStore(defaults: defaults).accessFolder(name: "shared", mode: .readOnly) == nil)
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

        // Every key it edits is a core setting of this build (USEFMGEN only
        // with fmgen).
        for key in MachineSettings.keys {
            #expect(EmulatorCore.settingInfo(key) != nil, "\(key)")
        }
        #expect(MachineSettings.keys.contains("USEFMGEN") == EmulatorCore.hasFeature(.fmgen))

        // Malformed values keep the defaults.
        let fallback = MachineSettings(values: ["clk_base": "123", "pc_model": "PC-88"])
        #expect(fallback.baseClock == MachineSettings().baseClock)
        #expect(fallback.model == .vx)

        // The defaults are the core's.
        #expect(MachineSettings() == MachineSettings.defaults)
        #expect(MachineSettings(values: [:]) == MachineSettings.defaults)
        for (key, value) in MachineSettings.defaults.values {
            let core = EmulatorCore.settingDefault(key)
            #expect(core != nil, "\(key)")
            #expect(MachineSettings(values: [key: core ?? ""]).values[key] == value, "\(key)")
        }
        #expect(MachineSettings.defaults.values.count == MachineSettings.keys.count)

        // Restoring keys returns them, and only them, to the defaults; values
        // are compared as this type formats them ("04" is "4").
        #expect(settings.keysDifferingFromDefaults(["SNDboard", "pc_model"]) == ["SNDboard", "pc_model"])
        let restored = settings.restoringDefaults(of: ["SNDboard", "pc_model"])
        #expect(restored.keysDifferingFromDefaults(["SNDboard", "pc_model"]).isEmpty)
        #expect(restored.changes(from: settings).map(\.key) == ["SNDboard", "pc_model"])
        #expect(MachineSettings(values: ["SNDboard": "04"]).keysDifferingFromDefaults(["SNDboard"])
                == MachineSettings(values: ["SNDboard": "4"]).keysDifferingFromDefaults(["SNDboard"]))

        // The lists offered (memory, multiplier: NP2kai for Windows; every
        // sample rate the core takes) and the FPU types this build includes.
        #expect(MachineSettings.memoryChoices.suffix(2) == [512, 1024])
        #expect(MachineSettings.multiplierChoices.count == 47)
        #expect(MachineSettings.sampleRateChoices == EmulatorCore.settingInfo("SampleHz")?.choices.map(UInt32.init))
        #expect(FPUType.available == [.softFloat])
        #expect(MachineSettings.defaults.fpu.isAvailable)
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
        // Stored under the names earlier versions used.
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
