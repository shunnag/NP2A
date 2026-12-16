//
// AppCommands.swift: the menu bar.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

struct AppCommands: Commands {
    let model: AppModel
    @Environment(\.openWindow) private var openWindow
    @Environment(\.openSettings) private var openSettings

    var body: some Commands {
        CommandGroup(replacing: .appInfo) {
            Button("About NP2A") { AboutPanel.show() }
        }
        CommandGroup(replacing: .newItem) {
            Button("Open Disk Image…") { model.openDiskImage() }
                .keyboardShortcut("o")
            Menu("Open Recent") {
                ForEach(model.bookmarks.recents) { bookmark in
                    Button(bookmark.name) { openRecent(bookmark) }
                }
                if !model.bookmarks.recents.isEmpty {
                    Divider()
                }
                Button("Clear Menu") { model.bookmarks.clearRecents() }
                    .disabled(model.bookmarks.recents.isEmpty)
            }
            Divider()
            Button("New Disk Image…") { model.showNewDisk = true }
                .keyboardShortcut("n")
        }
        CommandGroup(after: .saveItem) {
            Button("Save Screenshot…") { model.saveScreenshot() }
                .keyboardShortcut("s", modifiers: [.command, .shift])
                .disabled(model.session.frameStore.sequence == 0 && !model.session.isRunning)
        }
        // After, not replacing, the standard items: text fields (the disk
        // label, Settings) keep Cut, Copy, Paste and Select All.
        CommandGroup(after: .pasteboard) {
            Divider()
            Button("Copy Screen") { model.copyScreen() }
                .keyboardShortcut("c", modifiers: [.command, .option])
                .disabled(!model.session.isRunning)
            Button("Paste as Keystrokes") { model.pasteText() }
                .keyboardShortcut("v", modifiers: [.command, .option])
                .disabled(!model.isRunning)
        }
        CommandGroup(before: .toolbar) {
            Button("Actual Size") { zoom(1) }
                .keyboardShortcut("1")
            Button("Double Size") { zoom(2) }
                .keyboardShortcut("2")
            Button("Triple Size") { zoom(3) }
                .keyboardShortcut("3")
            Button("Fit to Screen") { zoom(0) }
                .keyboardShortcut("0")
            Divider()
            Picker("Filter", selection: Bindable(model.preferences).filter) {
                Text("Sharp Bilinear").tag(ScreenFilter.sharpBilinear)
                Text("Nearest Neighbor").tag(ScreenFilter.nearest)
                Text("Bilinear").tag(ScreenFilter.linear)
            }
            Picker("Aspect Ratio", selection: Bindable(model.preferences).aspect) {
                Text("Square Pixels (16:10)").tag(AspectMode.squarePixels)
                Text("4:3 Display").tag(AspectMode.fourByThree)
            }
            Divider()
            Button(model.preferences.showsStatusBar ? "Hide Status Bar" : "Show Status Bar") {
                model.preferences.showsStatusBar.toggle()
            }
            .keyboardShortcut("/")
        }
        CommandMenu("Machine") {
            Button(model.isPaused ? "Resume" : "Pause") { model.togglePause() }
                .keyboardShortcut("p", modifiers: [.command, .option])
                .disabled(!model.session.isRunning)
            Button("Reset…") { model.requestReset() }
                .keyboardShortcut("r", modifiers: [.command, .option])
                .disabled(!model.session.isRunning)
            Divider()
            Picker("Speed", selection: Binding(get: { model.speedMode }, set: { model.speedMode = $0 })) {
                Text("Normal").tag(SpeedMode.normal)
                Text("No Wait").tag(SpeedMode.noWait)
            }
            Divider()
            Menu("Save State") {
                ForEach(1...EmulatorLibrary.stateSlotCount, id: \.self) { slot in
                    Button(slotTitle(slot)) { model.saveState(slot: slot) }
                }
            }
            .disabled(!model.session.isRunning)
            Menu("Load State") {
                ForEach(1...EmulatorLibrary.stateSlotCount, id: \.self) { slot in
                    Button(slotTitle(slot)) { model.loadState(slot: slot) }
                        .disabled(model.library.stateDate(slot: slot) == nil)
                }
            }
            .disabled(!model.session.isRunning)
            Divider()
            Menu("Send Key") {
                ForEach(SendableKey.all) { key in
                    Button(key.name) { model.sendKey(key) }
                }
            }
            .disabled(!model.isRunning)
            Toggle("Kana Lock", isOn: Binding(get: { model.input.keyboard.kanaLock },
                                             set: { model.input.keyboard.setKanaLock($0) }))
            Button(model.input.isMouseCaptured ? "Release Mouse" : "Capture Mouse") {
                model.input.toggleMouseCapture()
            }
            .keyboardShortcut("m", modifiers: [.command, .shift])
            .disabled(!model.isRunning)
        }
        CommandMenu("Drives") {
            ForEach(0..<4, id: \.self) { drive in
                Menu(driveTitle(drive)) {
                    DriveMenuContent(model: model, drive: drive)
                }
            }
            Divider()
            Button("Hard Disks…") {
                SettingsRouter.shared.selection = .drives
                openSettings()
            }
            Divider()
            Button("Insert CD-ROM…") { model.chooseCD() }
                .disabled(model.session.cdDrive == nil)
            Button("Eject CD-ROM") { model.insertCD(nil) }
                .disabled(model.session.cdPath == nil)
        }
        CommandGroup(replacing: .help) {
            Button("Acknowledgements") { openWindow(id: SceneID.acknowledgements) }
            Button("Show ROM Folder in Finder") {
                try? model.library.prepare()
                NSWorkspace.shared.activateFileViewerSelecting([model.library.romsDirectory])
            }
            // For bug reports: shown in place of the item above while Option is held.
            .modifierKeyAlternate(.option) {
                Button("Copy Diagnostics") {
                    Task { await Diagnostics.copy(model: model) }
                }
            }
        }
    }

    private func zoom(_ factor: Double) {
        NotificationCenter.default.post(name: .np2aZoom, object: factor)
    }

    private func slotTitle(_ slot: Int) -> String {
        if let date = model.library.stateDate(slot: slot) {
            return String(localized: "Slot \(slot) – \(date.formatted(date: .abbreviated, time: .shortened))")
        }
        return String(localized: "Slot \(slot) – Empty")
    }

    private func driveTitle(_ drive: Int) -> String {
        if let name = model.session.floppies[drive].url?.lastPathComponent {
            return String(localized: "FDD\(drive + 1): \(name)")
        }
        return String(localized: "FDD\(drive + 1)")
    }

    private func openRecent(_ bookmark: DiskBookmark) {
        switch bookmark.kind {
        case .floppy:
            model.insertRecent(bookmark, drive: model.firstEmptyDrive())
        case .hardDisk:
            if let url = model.bookmarks.open(bookmark, for: .hardDisk(.ide(0))) {
                model.attachHardDisk(url, slot: .ide(0))
            }
        case .cdrom:
            if let url = model.bookmarks.open(bookmark, for: .cdrom) {
                model.insertCD(url)
            }
        }
    }
}

/// The standard About panel with the core version.
enum AboutPanel {
    @MainActor
    static func show() {
        let credits = NSAttributedString(
            string: String(localized: "Emulator core: NP2kai \(EmulatorSession.coreVersion)\nNo ROM files are included."),
            attributes: [.font: NSFont.systemFont(ofSize: NSFont.smallSystemFontSize),
                         .foregroundColor: NSColor.secondaryLabelColor])
        NSApp.orderFrontStandardAboutPanel(options: [.credits: credits])
        NSApp.activate()
    }
}
