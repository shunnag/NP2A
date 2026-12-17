//
// MachineTypeTests.swift: the machine-type preference, the recent images'
// machine types, the Dock icon rule, the icon style, the Hard Disk menus
// and the V30 switch.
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
        #expect(CoreKind.allCases.map(\.displayName) == ["PC-9821", "PC-9801"])    }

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
        // The JSON an older build wrote: DiskBookmark without the new keys.
        let legacy = try urls.map { url -> [String: Any] in
            ["id": UUID().uuidString, "name": url.lastPathComponent, "path": url.path,
             "kind": "floppy", "data": try BookmarkStore.makeBookmark(for: url).base64EncodedString()]
        }
        let defaults = MemoryPreferenceStore()
        defaults.set(try JSONSerialization.data(withJSONObject: legacy), forKey: "NP2A.recentImages")
        let store = BookmarkStore(defaults: defaults, machine: .pc9801)
        #expect(store.recents.map(\.name) == ["disk0.hdm", "disk1.hdm"])
        #expect(store.recents.allSatisfy { $0.machine == .pc9821 && $0.machines == [.pc9821] })
        #expect(store.recents.allSatisfy { $0.opensWithoutAsking(in: .pc9821) && !$0.opensWithoutAsking(in: .pc9801) })
    }

    /// The list as the first build with two machine types (0732629) wrote
    /// it, with "mode" on PC-9801 entries only: each entry has that one
    /// machine type.
    @MainActor
    @Test func recentsOfTheFirstTwoTypeBuild() throws {
        let (base, urls) = try Self.images(2)
        defer { try? FileManager.default.removeItem(at: base) }
        var objects = try urls.map { url -> [String: Any] in
            ["id": UUID().uuidString, "name": url.lastPathComponent, "path": url.path,
             "kind": "floppy", "data": try BookmarkStore.makeBookmark(for: url).base64EncodedString()]
        }
        objects[1]["mode"] = "pc9801"
        let defaults = MemoryPreferenceStore()
        defaults.set(try JSONSerialization.data(withJSONObject: objects), forKey: "NP2A.recentImages")
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(store.recents.map(\.machines) == [[.pc9821], [.pc9801]])
        #expect(store.recents.map { $0.opening(in: .pc9821) } == [.opens, .asks(target: .pc9801, canOpenHere: true)])
        #expect(store.recents.map { $0.opening(in: .pc9801) } == [.asks(target: .pc9821, canOpenHere: true), .opens])
    }

    /// An entry records every machine type it has been opened in: opening
    /// it in another one adds that one (it then opens without a question in
    /// either), opening it again in one it has changes nothing but the
    /// last; a PC-9801 session adding an image keeps the other entries,
    /// whatever their machine types; the list round-trips through the
    /// store; the stored form stays what earlier builds wrote for entries
    /// of one machine type; and older builds still read every entry of the
    /// new list.
    @MainActor
    @Test func recentsRecordTheirMachineTypes() throws {
        let (base, urls) = try Self.images(4)
        defer { try? FileManager.default.removeItem(at: base) }
        let defaults = RecordingPreferenceStore()
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        store.addRecent(urls[0], kind: .floppy)
        store.addRecent(urls[1], kind: .hardDisk)
        #expect(store.recents.map(\.machines) == [[.pc9821], [.pc9821]])

        store.setMachine(.pc9801)
        store.addRecent(urls[2], kind: .floppy)
        #expect(store.recents.map(\.name) == ["disk2.hdm", "disk1.hdm", "disk0.hdm"], "the entries stay")
        #expect(store.recents.map(\.machines) == [[.pc9801], [.pc9821], [.pc9821]])
        // Opened in the PC-9801 machine too: its entry moves up and has both
        // machine types, the PC-9801 one last.
        store.addRecent(urls[0], kind: .floppy)
        #expect(store.recents.map(\.name) == ["disk0.hdm", "disk2.hdm", "disk1.hdm"])
        #expect(store.recents.map(\.machines) == [[.pc9821, .pc9801], [.pc9801], [.pc9821]])
        #expect(store.recents[0].machine == .pc9801)
        #expect(store.recents[0].opening(in: .pc9821) == .opens && store.recents[0].opening(in: .pc9801) == .opens)
        // And again in the PC-9821 machine: still both, that one last.
        store.addRecent(urls[0], kind: .floppy, machine: .pc9821)
        #expect(store.recents[0].machines == [.pc9821, .pc9801] && store.recents[0].machine == .pc9821)
        // The same machine type again changes nothing.
        store.addRecent(urls[2], kind: .floppy)
        #expect(store.recents[0].name == "disk2.hdm" && store.recents[0].machines == [.pc9801])
        #expect(store.recents(of: .floppy).count == 2 && store.recents(of: .hardDisk).count == 1)

        // Round trip: a new store reads the same list, machine types included.
        let reread = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(reread.recents == store.recents)
        // The stored form: "mode" (the last machine type) only on entries
        // last opened in the PC-9801 machine, "modes" only on entries of
        // both machine types.
        let data = try #require(defaults.data(forKey: "NP2A.recentImages"))
        let objects = try #require(try JSONSerialization.jsonObject(with: data) as? [[String: Any]])
        #expect(objects.map { $0["mode"] as? String } == ["pc9801", nil, nil])
        #expect(objects.map { $0["modes"] as? [String] } == [nil, ["pc9821", "pc9801"], nil])

        // An older build's DiskBookmark: every entry decodes. 0732629 knew
        // "mode" alone, and takes it as the entry's one machine type: the
        // last one.
        struct OldDiskBookmark: Codable {
            var id: UUID
            var name: String
            var path: String
            var kind: DiskImageKind
            var data: Data
            var mode: String?
        }
        let old = try JSONDecoder().decode([OldDiskBookmark].self, from: data)
        #expect(old.map(\.name) == store.recents.map(\.name))
        #expect(old.map(\.mode) == ["pc9801", nil, nil])
        // What that build writes back: "modes" gone, each entry has its last
        // machine type only, and nothing is lost.
        let rewritten = try JSONEncoder().encode(old)
        defaults.set(rewritten, forKey: "NP2A.recentImages")
        let afterOldBuild = BookmarkStore(defaults: defaults, machine: .pc9821)
        #expect(afterOldBuild.recents.map(\.machines) == [[.pc9801], [.pc9821], [.pc9821]])

        // Machine types NP2A does not know: "mode" reads as the PC-9821
        // machine, "modes" keeps them (written back as they were) and
        // otherwise ignores them; the entries are kept.
        var objectsWithUnknown = objects
        objectsWithUnknown[0]["mode"] = "pc9800"
        objectsWithUnknown[1]["modes"] = ["pc9801", "pc9800"]
        defaults.set(try JSONSerialization.data(withJSONObject: objectsWithUnknown), forKey: "NP2A.recentImages")
        let tolerant = BookmarkStore(defaults: defaults, machine: .pc9801)
        #expect(tolerant.recents.count == 3)
        #expect(tolerant.recents[0].machines == [.pc9821])
        #expect(tolerant.recents[1].machines == [.pc9821, .pc9801])
        tolerant.addRecent(urls[0], kind: .floppy, machine: .pc9821)
        let keptData = try #require(defaults.data(forKey: "NP2A.recentImages"))
        let kept = try #require(try JSONSerialization.jsonObject(with: keptData) as? [[String: Any]])
        #expect(kept.first { $0["name"] as? String == "disk0.hdm" }?["modes"] as? [String] == ["pc9821", "pc9801", "pc9800"])
        store.endAllAccess()
        reread.endAllAccess()
    }

    /// Opening a recent image whose file moved renews its bookmark and keeps
    /// the machine types the entry has (the app records the machine type it
    /// opens with only once the image is in).
    @MainActor
    @Test func openingKeepsTheRecordedMachineTypes() throws {
        let (base, urls) = try Self.images(1)
        defer { try? FileManager.default.removeItem(at: base) }
        let defaults = MemoryPreferenceStore()
        let store = BookmarkStore(defaults: defaults, machine: .pc9821)
        store.addRecent(urls[0], kind: .floppy, machine: .pc9801)
        store.addRecent(urls[0], kind: .floppy, machine: .pc9821)
        let moved = base.appending(path: "moved.hdm")
        try FileManager.default.moveItem(at: urls[0], to: moved)
        let entry = try #require(store.recents.first)
        #expect(entry.machines == [.pc9821, .pc9801] && entry.machine == .pc9821)
        let url = try #require(store.open(entry, for: .floppy(0)))
        #expect(url.lastPathComponent == "moved.hdm")
        // A renewed bookmark is added for the new path (the entry of the old
        // one stays, as before); every entry keeps the machine types.
        #expect(!store.recents.isEmpty && store.recents.allSatisfy { $0.machines == [.pc9821, .pc9801] })
        #expect(store.recents.first?.machine == .pc9821)
        store.endAllAccess()
    }

    /// Which recent images ask before they open, and what the question
    /// offers: one opened in the machine type that runs opens at once; one
    /// only ever opened in the other offers to switch to it or to open it
    /// here; a CD-ROM image in the PC-9801 machine, which has no CD-ROM
    /// drive, offers only the switch to the PC-9821 machine, whatever it
    /// was opened in.
    @Test func recentOpening() {
        func entry(_ kind: DiskImageKind, _ machines: [CoreKind]) -> DiskBookmark {
            var bookmark = DiskBookmark(name: "x", path: "/x", kind: kind, data: Data(), machine: machines[0])
            for machine in machines.dropFirst() {
                bookmark.recordOpened(in: machine)
            }
            return bookmark
        }
        for kind in [DiskImageKind.floppy, .hardDisk] {
            #expect(entry(kind, [.pc9821]).opening(in: .pc9821) == .opens)
            #expect(entry(kind, [.pc9821]).opening(in: .pc9801) == .asks(target: .pc9821, canOpenHere: true))
            #expect(entry(kind, [.pc9801]).opening(in: .pc9821) == .asks(target: .pc9801, canOpenHere: true))
            #expect(entry(kind, [.pc9801]).opening(in: .pc9801) == .opens)
            #expect(entry(kind, [.pc9801, .pc9821]).opening(in: .pc9801) == .opens)
            #expect(entry(kind, [.pc9821, .pc9801]).opening(in: .pc9821) == .opens)
        }
        #expect(entry(.cdrom, [.pc9821]).opening(in: .pc9821) == .opens)
        #expect(entry(.cdrom, [.pc9821]).opening(in: .pc9801) == .asks(target: .pc9821, canOpenHere: false))
        // (A CD-ROM image recorded in the PC-9801 machine: data NP2A never
        // writes, as it cannot open one there.)
        #expect(entry(.cdrom, [.pc9801]).opening(in: .pc9801) == .asks(target: .pc9821, canOpenHere: false))
        #expect(entry(.cdrom, [.pc9821, .pc9801]).opening(in: .pc9801) == .asks(target: .pc9821, canOpenHere: false))
        #expect(entry(.cdrom, [.pc9801]).opening(in: .pc9821) == .asks(target: .pc9801, canOpenHere: true))
        #expect(!CoreCatalog(.pc9801).canUse(.cdrom) && CoreCatalog(.pc9801).canUse(.floppy))
        #expect(CoreCatalog(.pc9821).canUse(.cdrom))
    }

    // MARK: Drives and the V30

    /// The Hard Disk menus: in the PC-9821 machine the IDE units set to a
    /// hard disk or holding an image and the CD-ROM drive in its unit's
    /// place, then SCSI IDs 0-3; in the PC-9801 machine both SASI units,
    /// with an image or without, then SCSI IDs 0-3.
    @Test func hardDiskMenuEntries() {
        let scsi = (0..<4).map { HardDiskMenuEntry.hardDisk(.scsi($0)) }
        let sasi = CoreCatalog(.pc9801).hardDiskMenuEntries(ideTypes: MachineSettings(kind: .pc9801).ideTypes,
                                                              cdDrive: nil, attached: [])
        #expect(sasi == [.hardDisk(.ide(0)), .hardDisk(.ide(1))] + scsi)
        // IDE types never read in the PC-9801 machine change nothing.
        #expect(CoreCatalog(.pc9801).hardDiskMenuEntries(ideTypes: [.none, .none, .none, .none], cdDrive: nil,
                                                         attached: [.ide(1)]) == sasi)
        let ide = CoreCatalog(.pc9821).hardDiskMenuEntries(ideTypes: [.hardDisk, .hardDisk, .cdrom, .none], cdDrive: 2,
                                                             attached: [])
        #expect(ide == [.hardDisk(.ide(0)), .hardDisk(.ide(1)), .cd(unit: 2)] + scsi)
        let withImage = CoreCatalog(.pc9821).hardDiskMenuEntries(ideTypes: [.hardDisk, .none, .cdrom, .none], cdDrive: 2,
                                                                   attached: [.ide(3)])
        #expect(withImage == [.hardDisk(.ide(0)), .cd(unit: 2), .hardDisk(.ide(3))] + scsi)
    }

    /// The PC-9801 machine's CPU choice, DIP switch SW3-8, belongs to the
    /// Machine pane's Restore Defaults: with the V30 chosen the pane is not
    /// at its defaults, restoring asks first (it takes effect at a reset)
    /// and sets the 80286 again, and no other DIP switch changes. The
    /// PC-9821 machine's Machine pane does not show the switch.
    @MainActor
    @Test func v30SwitchRestore() {
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        var settings = MachineSettings(kind: .pc9801)
        #expect(!settings.selectsV30)
        #expect(SettingsPane.machine.isAtDefaults(settings, preferences))
        #expect(SettingsPane.machine.showsV30Switch(in: .pc9801) && !SettingsPane.machine.showsV30Switch(in: .pc9821))
        #expect(!SettingsPane.advanced.showsV30Switch(in: .pc9801))
        // Another DIP switch, set in the Advanced pane, then the V30.
        var bytes = settings[bytes: "DIPswtch"]
        bytes[1] ^= 0x20
        settings[bytes: "DIPswtch"] = bytes
        #expect(SettingsPane.machine.isAtDefaults(settings, preferences), "the Advanced pane's switches")
        settings.selectsV30 = true
        #expect(settings.selectsV30 && settings[bytes: "DIPswtch"][1] == bytes[1])
        #expect(!SettingsPane.machine.isAtDefaults(settings, preferences))
        #expect(SettingsPane.machine.restoreTakesEffectAtReset(settings))
        SettingsPane.machine.restoreDefaults(&settings, preferences)
        #expect(!settings.selectsV30)
        #expect(settings[bytes: "DIPswtch"] == bytes, "only SW3-8 is restored")
        #expect(SettingsPane.machine.isAtDefaults(settings, preferences))
        #expect(!SettingsPane.advanced.isAtDefaults(settings, preferences))

        // The PC-9821 machine: the Machine pane leaves the switch to the
        // Advanced pane.
        var pc9821 = MachineSettings(kind: .pc9821)
        pc9821.selectsV30 = true
        #expect(SettingsPane.machine.isAtDefaults(pc9821, preferences))
        #expect(!SettingsPane.advanced.isAtDefaults(pc9821, preferences))
    }
}
