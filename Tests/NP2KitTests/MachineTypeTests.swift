//
// MachineTypeTests.swift: the machine-type preference, the recent images'
// machine types, the Dock icon rule and the icon style.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

struct MachineTypeTests {
    /// The machine type is the PC-9821 one with nothing stored, as in every
    /// install from before there were two; reading it stores nothing, a
    /// value NP2A does not know reads as the PC-9821 machine, and a switch
    /// stores the raw value under NP2A.machineMode.
    @MainActor
    @Test func machineModePreference() {
        let store = MemoryPreferenceStore()
        let preferences = AppPreferences(store: store)
        #expect(preferences.machineMode == .pc9821)
        #expect(store.values.isEmpty, "reading stores nothing")
        preferences.machineMode = .pc9801
        #expect(store.values["NP2A.machineMode"] as? String == "pc9801")
        #expect(AppPreferences(store: store).machineMode == .pc9801)
        // No pane's Restore Defaults returns it.
        for pane in SettingsPane.allCases {
            #expect(!pane.preferenceKeys.contains(.machineMode), "\(pane)")
        }
        store.set("pc9800", forKey: "NP2A.machineMode")
        #expect(AppPreferences(store: store).machineMode == .pc9821)
    }

    /// The machine-type controls take a choice whenever no switch is under
    /// way: their state depends on nothing else (not on whether a machine
    /// runs, is stopped or failed to start).
    @Test func machineTypeControlsIgnoreTheSession() {
        #expect(MachineTypeSwitch.controlsEnabled(switchInProgress: false))
        #expect(!MachineTypeSwitch.controlsEnabled(switchInProgress: true))
        #expect(CoreKind.pc9821.other == .pc9801 && CoreKind.pc9801.other == .pc9821)
        #expect(CoreKind.allCases.map(\.displayName) == ["PC-9821", "PC-9801"])
    }

    /// The Dock icon: Ra43 for the PC-9821 machine, RA2 for the PC-9801
    /// machine, DA/U2 for it once it was reset with 1.44 MB floppy support
    /// on (not while the change waits for a reset). A fresh PC-9801 machine
    /// (the core's defaults: support off) shows the RA2.
    @Test func dockIconRule() {
        let fresh = MachineSettings(kind: .pc9801)
        #expect(fresh[bool: MachineIcon.floppy144Key] == false)
        var tracker = ResetTracker()
        tracker.machineWasReset(settings: fresh.values, images: [:])
        #expect(tracker.baseline[MachineIcon.floppy144Key] == "false", "the reset records the setting")
        #expect(MachineIcon.icon(for: .pc9801, settingsAtReset: tracker.baseline) == .ra2)
        #expect(MachineIcon.icon(for: .pc9801, settingsAtReset: [:]) == .ra2, "no reset recorded")

        var changed = fresh
        changed[bool: MachineIcon.floppy144Key] = true
        tracker.wrote([MachineIcon.floppy144Key], before: fresh.values)
        #expect(tracker.pending(settings: changed.values, images: [:]) == [MachineIcon.floppy144Key])
        #expect(MachineIcon.icon(for: .pc9801, settingsAtReset: tracker.baseline) == .ra2, "not before the reset")
        tracker.machineWasReset(settings: changed.values, images: [:])
        #expect(MachineIcon.icon(for: .pc9801, settingsAtReset: tracker.baseline) == .dau2)
        #expect(MachineIcon.icon(for: .pc9801, settingsAtReset: ["USE144FD": "1"]) == .dau2)

        // The PC-9821 machine always has 1.44 MB support and its own icon.
        for value in ["true", "false"] {
            #expect(MachineIcon.icon(for: .pc9821, settingsAtReset: ["USE144FD": value]) == .ra43)
        }
        #expect(MachineIcon.allCases.map(\.rawValue) == ["Neko98-Ra43", "Neko98-RA2", "Neko98-DAU2"])
    }

    /// The artwork for the icon style: dark for the dark styles and for the
    /// automatic ones in the dark interface; light for the default style
    /// (no value), the light styles, and values NP2A does not know.
    @Test func iconStyleArtwork() {
        for dark in [false, true] {
            #expect(!IconStyle.usesDarkArtwork(theme: nil, interfaceIsDark: dark), "default style")
            for family in ["Regular", "Clear", "Tinted"] {
                #expect(!IconStyle.usesDarkArtwork(theme: family + "Light", interfaceIsDark: dark))
                #expect(IconStyle.usesDarkArtwork(theme: family + "Dark", interfaceIsDark: dark))
                #expect(IconStyle.usesDarkArtwork(theme: family + "Automatic", interfaceIsDark: dark) == dark)
            }
            #expect(!IconStyle.usesDarkArtwork(theme: "", interfaceIsDark: dark))
            #expect(!IconStyle.usesDarkArtwork(theme: "Something", interfaceIsDark: dark))
        }
        #expect(IconStyle.themeKey == "AppleIconAppearanceTheme")
    }

    // MARK: Recent images

    static func images(_ count: Int) throws -> (base: URL, urls: [URL]) {
        let base = try LibraryTests.temporaryDirectory()
        let urls = (0..<count).map { base.appending(path: "disk\($0).hdm") }
        for url in urls {
            try Data(count: 16).write(to: url)
        }
        return (base, urls)
    }

    /// Recent images as builds from before the machine types wrote them
    /// (no machine type) are the PC-9821 machine's, and none is lost.
    @MainActor
    @Test func legacyRecentsArePC9821() throws {
        let (base, urls) = try Self.images(2)
        defer { try? FileManager.default.removeItem(at: base) }
        // The JSON an older build wrote: DiskBookmark without the new key.
        let legacy = try urls.map { url -> [String: Any] in
            ["id": UUID().uuidString, "name": url.lastPathComponent, "path": url.path,
             "kind": "floppy", "data": try BookmarkStore.makeBookmark(for: url).base64EncodedString()]
        }
        let defaults = MemoryPreferenceStore()
        defaults.set(try JSONSerialization.data(withJSONObject: legacy), forKey: "NP2A.recentImages")
        let store = BookmarkStore(defaults: defaults, machine: .pc9801)
        #expect(store.recents.map(\.name) == ["disk0.hdm", "disk1.hdm"])
        #expect(store.recents.allSatisfy { $0.machine == .pc9821 })
        #expect(store.recents.allSatisfy { $0.opensWithoutAsking(in: .pc9821) && !$0.opensWithoutAsking(in: .pc9801) })
    }

    /// Opening an image records the machine type it was opened with, and
    /// opening it again in the other machine type changes it; a PC-9801
    /// session adding an image keeps the other entries, whatever their
    /// machine type; the list round-trips through the store; and an older
    /// build (a DiskBookmark without the machine type) still reads every
    /// entry of the new list.
    @MainActor
    @Test func recentsRecordTheirMachineType() throws {
        let (base, urls) = try Self.images(4)
        defer { try? FileManager.default.removeItem(at: base) }
        let defaults = RecordingPreferenceStore()
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        store.addRecent(urls[0], kind: .floppy)
        store.addRecent(urls[1], kind: .hardDisk)
        #expect(store.recents.map(\.machine) == [.pc9821, .pc9821])

        store.setMachine(.pc9801)
        store.addRecent(urls[2], kind: .floppy)
        #expect(store.recents.map(\.name) == ["disk2.hdm", "disk1.hdm", "disk0.hdm"], "the entries stay")
        #expect(store.recents.map(\.machine) == [.pc9801, .pc9821, .pc9821])
        // Opened again in the PC-9801 machine: its entry moves up and takes
        // that machine type.
        store.addRecent(urls[0], kind: .floppy)
        #expect(store.recents.map(\.name) == ["disk0.hdm", "disk2.hdm", "disk1.hdm"])
        #expect(store.recents.map(\.machine) == [.pc9801, .pc9801, .pc9821])
        // And back in the PC-9821 machine.
        store.addRecent(urls[2], kind: .floppy, machine: .pc9821)
        #expect(store.recents.first?.name == "disk2.hdm" && store.recents.first?.machine == .pc9821)
        #expect(store.recents(of: .floppy).count == 2 && store.recents(of: .hardDisk).count == 1)

        // Round trip: a new store reads the same list, machine types included.
        let reread = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(reread.recents == store.recents)
        // The stored form: the key only on PC-9801 entries.
        let data = try #require(defaults.data(forKey: "NP2A.recentImages"))
        let objects = try #require(try JSONSerialization.jsonObject(with: data) as? [[String: Any]])
        #expect(objects.map { $0["mode"] as? String } == [nil, "pc9801", nil])

        // An older build's DiskBookmark: every entry decodes.
        struct OldDiskBookmark: Codable {
            var id: UUID
            var name: String
            var path: String
            var kind: DiskImageKind
            var data: Data
        }
        let old = try JSONDecoder().decode([OldDiskBookmark].self, from: data)
        #expect(old.map(\.name) == store.recents.map(\.name))

        // A machine type NP2A does not know reads as the PC-9821 machine,
        // and the entry is kept.
        var objectsWithUnknown = objects
        objectsWithUnknown[0]["mode"] = "pc9800"
        defaults.set(try JSONSerialization.data(withJSONObject: objectsWithUnknown), forKey: "NP2A.recentImages")
        let tolerant = BookmarkStore(defaults: defaults, machine: .pc9801)
        #expect(tolerant.recents.count == 3)
        #expect(tolerant.recents.first?.machine == .pc9821)
        store.endAllAccess()
        reread.endAllAccess()
    }

    /// Opening a recent image whose file moved renews its bookmark and keeps
    /// the machine type the entry has (the app records the machine type it
    /// opens with only once the image is in).
    @MainActor
    @Test func openingKeepsTheRecordedMachineType() throws {
        let (base, urls) = try Self.images(1)
        defer { try? FileManager.default.removeItem(at: base) }
        let defaults = MemoryPreferenceStore()
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        store.addRecent(urls[0], kind: .floppy, machine: .pc9801)
        let moved = base.appending(path: "moved.hdm")
        try FileManager.default.moveItem(at: urls[0], to: moved)
        let entry = try #require(store.recents.first)
        let url = try #require(store.open(entry, for: .floppy(0)))
        #expect(url.lastPathComponent == "moved.hdm")
        // A renewed bookmark is added for the new path (the entry of the old
        // one stays, as before); every entry keeps the machine type.
        #expect(!store.recents.isEmpty && store.recents.allSatisfy { $0.machine == .pc9801 })
        store.endAllAccess()
    }
}
