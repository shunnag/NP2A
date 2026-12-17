//
// DriveMenus.swift: the drive menus, shared by the menu bar and the toolbar.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// Names of drives and hard disk slots in the drive menus, the toolbar and
/// the status bar, as NP2kai's Windows version names them: FDD1...FDD4,
/// IDE #0...#3 (SASI #0 and #1 in the PC-9801 machine, which has no IDE
/// controller: Windows' IDR_SASIMENU) and SCSI #0...#3.
@MainActor
enum DriveNames {
    /// The machine type whose slots the names are of (AppModel keeps it).
    static var machineType = CoreKind.pc9821

    static func floppy(_ drive: Int, url: URL?) -> String {
        if let name = url?.lastPathComponent {
            return String(localized: "FDD\(drive + 1): \(name)")
        }
        return String(localized: "FDD\(drive + 1)")
    }

    static func slot(_ slot: DiskSlot) -> String {
        Self.slot(slot, machine: machineType)
    }

    /// The slot's name in a machine type.
    static func slot(_ slot: DiskSlot, machine: CoreKind) -> String {
        switch slot {
        case .ide(let unit) where machine == .pc9801: String(localized: "SASI #\(unit)")
        case .ide(let unit): String(localized: "IDE #\(unit)")
        case .scsi(let id): String(localized: "SCSI #\(id)")
        }
    }

    /// The slot and the file name of its image.
    static func slot(_ slot: DiskSlot, path: String?) -> String {
        guard let path else { return Self.slot(slot) }
        let name = fileName(path)
        return switch slot {
        case .ide(let unit) where machineType == .pc9801: String(localized: "SASI #\(unit): \(name)")
        case .ide(let unit): String(localized: "IDE #\(unit): \(name)")
        case .scsi(let id): String(localized: "SCSI #\(id): \(name)")
        }
    }

    /// The CD-ROM drive and the file name of its disc.
    static func cd(path: String?) -> String {
        guard let path else { return String(localized: "CD-ROM") }
        return String(localized: "CD-ROM: \(fileName(path))")
    }

    /// The CD-ROM drive in the Hard Disk menus, in its IDE unit's place:
    /// "IDE #1: CD-ROM", with the disc's file name after a dash.
    static func cd(unit: Int, path: String?) -> String {
        guard let path else { return String(localized: "IDE #\(unit): CD-ROM") }
        return String(localized: "IDE #\(unit): CD-ROM – \(fileName(path))")
    }

    static func fileName(_ path: String) -> String {
        URL(fileURLWithPath: path).lastPathComponent
    }

    /// A menu title with a warning sign after it (text presentation, so
    /// that it takes the menu's colour).
    static func withWarning(_ title: String) -> String {
        "\(title) \u{26A0}\u{FE0E}"
    }
}

/// A floppy drive: open, recent images, eject, write protection (Windows:
/// FDD1 > Open..., Eject).
struct DriveMenuContent: View {
    let model: AppModel
    let drive: Int

    var body: some View {
        let state = model.session.floppies[drive]
        Button("Open…") { model.chooseFloppy(drive: drive) }
        RecentImagesMenu(model: model, kind: .floppy) { bookmark in
            model.insertRecent(bookmark, drive: drive)
        }
        Divider()
        Button("Eject") { model.ejectFloppy(drive) }
            .disabled(state.isEmpty)
        Toggle("Write Protect", isOn: Binding(get: { state.isReadOnly },
                                              set: { _ in model.toggleWriteProtect(drive) }))
            .disabled(state.isEmpty || !state.isReady)
    }
}

/// The hard disk slots and the CD-ROM drive, one submenu each, then new
/// images and the drive settings (Windows: Harddisk > IDE #0...#3,
/// SCSI #0...#3; Emulate > New disk).
struct HardDiskMenuContent: View {
    let model: AppModel
    /// The toolbar's Hard Disk button leaves the CD-ROM drive out while the
    /// CD-ROM button is in the toolbar; the menu bar lists it in a section
    /// of its own (CDUnitMenuContent).
    var includesCD = true
    /// New Hard Disk Image and Drive Settings after the slots.
    var includesActions = true

    var body: some View {
        ForEach(model.hardDiskMenuEntries) { entry in
            switch entry {
            case .hardDisk(let slot):
                // A warning sign in the title where NP2A cannot open the
                // image: the menu bar drops a submenu's symbol.
                let title = DriveNames.slot(slot, path: model.hardDisks[slot])
                Menu(model.hardDiskProblems[slot] == nil ? title : DriveNames.withWarning(title)) {
                    HardDiskSlotMenuContent(model: model, slot: slot)
                }
            case .cd(let unit):
                if includesCD {
                    Menu(DriveNames.cd(unit: unit, path: model.session.cdPath)) {
                        CDMenuContent(model: model)
                    }
                }
            }
        }
        if includesActions {
            Divider()
            HardDiskMenuActions(model: model)
        }
    }
}

/// The CD-ROM units among the IDE slots (the menu bar's CD-ROM section).
struct CDUnitMenuContent: View {
    let model: AppModel

    var body: some View {
        ForEach(model.hardDiskMenuEntries) { entry in
            if case .cd(let unit) = entry {
                Menu(DriveNames.cd(unit: unit, path: model.session.cdPath)) {
                    CDMenuContent(model: model)
                }
            }
        }
    }
}

/// New Hard Disk Image, and Drive Settings, which opens Settings > Drives.
struct HardDiskMenuActions: View {
    let model: AppModel
    @Environment(\.openSettings) private var openSettings

    var body: some View {
        Button("New Hard Disk Image…") { model.showNewDisk(.hardDisk) }
        Button("Drive Settings…") {
            SettingsRouter.shared.selection = .drives
            openSettings()
        }
    }
}

/// One hard disk slot: open, recent images, remove. Changes take effect at
/// the next reset.
struct HardDiskSlotMenuContent: View {
    let model: AppModel
    let slot: DiskSlot

    var body: some View {
        if let problem = model.hardDiskProblems[slot], let path = model.hardDisks[slot] {
            // Why the image does not open, and the way to choose it again
            // (which also gives NP2A access to it).
            Text(problem.title)
            Button("Choose “\(DriveNames.fileName(path))”…") { model.chooseHardDisk(slot: slot, near: path) }
            Divider()
        }
        Button("Open…") { model.chooseHardDisk(slot: slot) }
        RecentImagesMenu(model: model, kind: .hardDisk) { bookmark in
            model.attachRecentHardDisk(bookmark, slot: slot)
        }
        Divider()
        Button("Remove") { model.attachHardDisk(nil, slot: slot) }
            .disabled(model.hardDisks[slot] == nil)
        if model.isHardDiskChangePending(slot) {
            Divider()
            Text("Changes take effect when the machine is reset.")
        }
    }
}

/// The CD-ROM drive: open, recent images, eject.
struct CDMenuContent: View {
    let model: AppModel

    var body: some View {
        Button("Open…") { model.chooseCD() }
        RecentImagesMenu(model: model, kind: .cdrom) { bookmark in
            model.insertRecentCD(bookmark)
        }
        Divider()
        Button("Eject") { model.insertCD(nil) }
            .disabled(model.session.cdPath == nil)
    }
}

/// Open Recent with the recent images of one kind.
struct RecentImagesMenu: View {
    let model: AppModel
    let kind: DiskImageKind
    let open: @MainActor (DiskBookmark) -> Void

    var body: some View {
        Menu("Open Recent") {
            let recents = model.bookmarks.recents(of: kind)
            ForEach(recents) { bookmark in
                RecentImageButton(model: model, bookmark: bookmark, open: open)
            }
            if recents.isEmpty {
                Text("No Recent Disks")
            }
        }
    }
}

/// A recent image in a menu. One that asks before it opens (one only ever
/// opened in the other mode: AppModel.openRecent(_:open:)) shows that mode
/// as the item's secondary text, and its accessibility label names the
/// mode after the file name (AppModel.recentAccessibilityLabel(_:)).
/// Whether SwiftUI gives that label to the menu item it builds is checked
/// with VoiceOver, not by the self-test (which sees no menu items for it).
struct RecentImageButton: View {
    let model: AppModel
    let bookmark: DiskBookmark
    let open: @MainActor (DiskBookmark) -> Void

    var body: some View {
        Button {
            model.openRecent(bookmark) { open(bookmark) }
        } label: {
            Text(verbatim: bookmark.name)
            if let machine = model.recentSubtitle(bookmark) {
                Text(verbatim: machine)
            }
        }
        .accessibilityLabel(Text(verbatim: model.recentAccessibilityLabel(bookmark)))
    }
}
