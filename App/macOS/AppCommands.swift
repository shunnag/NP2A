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

    var body: some Commands {
        CommandGroup(replacing: .appInfo) {
            Button("About NP2A-RS") { AboutPanel.show() }
            #if NP2A_SPARKLE
            if let updates = model.updates {
                CheckForUpdatesButton(updates: updates)
            }
            #endif
        }
        CommandGroup(replacing: .newItem) {
            Button("Open Disk Image…") { model.openDiskImage() }
                .keyboardShortcut("o")
            Menu("Open Recent") {
                ForEach(model.bookmarks.recents) { bookmark in
                    RecentImageButton(model: model, bookmark: bookmark) { openRecent($0) }
                }
                if !model.bookmarks.recents.isEmpty {
                    Divider()
                }
                Button("Clear Menu") { model.bookmarks.clearRecents() }
                    .disabled(model.bookmarks.recents.isEmpty)
            }
            Divider()
            Button("New Disk Image…") { model.showNewDisk(.floppy) }
                .keyboardShortcut("n")
        }
        CommandGroup(after: .saveItem) {
            Button("Save Screenshot…") { model.saveScreenshot() }
                .keyboardShortcut("s", modifiers: [.command, .shift])
                .disabled(model.session.frameStore.sequence == 0 && !model.session.isRunning)
        }
        // NP2kai for Windows: the VM configuration's Load and Save.
        CommandGroup(replacing: .importExport) {
            Button("Import Settings…") { model.importSettings() }
                .disabled(!model.session.isRunning)
            Button("Export Settings…") { model.exportSettings() }
                .disabled(!model.session.isRunning)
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
            if let endpoint = model.session.textTransfer {
                Divider()
                if endpoint.ready {
                    Button("Send Clipboard Text to Windows") { model.sendClipboardText(endpoint) }
                        .disabled(!model.isRunning || endpoint.pending)
                    Button("Copy Text from Windows") { model.receiveClipboardText(endpoint) }
                        .disabled(!model.isRunning || !endpoint.hasText)
                } else {
                    Button("Start NPCLIP in Windows…") { model.showTextInstructions() }
                }
            }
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
                model.toggleStatusBar()
            }
            .keyboardShortcut("/")
            // Full screen shows the picture only; the item would change the
            // window's bar unseen.
            .disabled(model.isFullScreen)
        }
        CommandMenu("Machine") {
            // Asks first while a machine runs (AppModel.chooseMachineType),
            // on the main window. (A menu shows the mode that runs each time
            // it opens, so a question cancelled leaves nothing to put back.)
            Picker("Machine Mode", selection: Binding(get: { model.machineType },
                                                      set: { kind in Task { await model.chooseMachineType(kind) } })) {
                ForEach(CoreKind.allCases, id: \.self) { kind in
                    Text(verbatim: kind.displayName).tag(kind)
                }
            }
            .disabled(!model.machineTypeControlsEnabled)
            Divider()
            Button(model.isPaused ? "Resume" : "Pause") { model.togglePause() }
                .keyboardShortcut("p", modifiers: [.command, .option])
                .disabled(!model.session.isRunning)
            Button("Reset…") { model.requestReset() }
                .keyboardShortcut("r", modifiers: [.command, .option])
                .disabled(!model.session.isRunning)
            Divider()
            Picker("Speed", selection: Binding(get: { model.speedMode }, set: { model.speedMode = $0 })) {
                Text("Normal").tag(SpeedMode.normal)
                Text("Fast forward until a key or click").tag(SpeedMode.untilInput)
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
                        .disabled(model.library.stateDate(slot: slot, kind: model.machineType) == nil)
                }
            }
            .disabled(!model.session.isRunning)
            Divider()
            Menu("Send Key") {
                ForEach(SendableKey.all) { key in
                    Button(key.name) { model.sendKey(key) }
                        .help(sendKeyHelp(key))
                }
            }
            .disabled(!model.isRunning)
            Toggle("Kana Lock", isOn: Binding(get: { model.input.keyboard.kanaLock },
                                             set: { model.input.keyboard.setKanaLock($0) }))
            // NP2kai for Windows: Device > Keyboard (KEY_MODE and XSHIFT, in
            // np2a.ini; also in Settings > Input).
            Menu("Keyboard Mode") {
                Picker("Keys", selection: machineNumber("KEY_MODE")) {
                    Text("Keyboard").tag(0)
                    Text("Keys as Joystick 1").tag(1)
                    Text("Keys as Joystick 2").tag(2)
                }
                .pickerStyle(.inline)
                .labelsHidden()
                Divider()
                Toggle("SHIFT Locks When Pressed", isOn: shiftLock(1))
                Toggle("CTRL Locks When Pressed", isOn: shiftLock(2))
                Toggle("GRPH Locks When Pressed", isOn: shiftLock(4))
            }
            .disabled(!model.settingsEditor.isLoaded)
            Button(model.input.isMouseCaptured ? "Release Mouse" : "Capture Mouse") {
                model.input.toggleMouseCapture()
            }
            .keyboardShortcut("m", modifiers: [.command, .shift])
            .disabled(!model.isRunning)
            // NP2kai's Emulate > MIDI Panic: every MIDI port lets go of its
            // notes.
            Button("MIDI Panic") { model.midiPanic() }
                .disabled(!model.canPanicMIDI)
        }
        // As NP2kai's Windows version: FDD1...FDD4, then the hard disks.
        CommandMenu("Drives") {
            ForEach(0..<4, id: \.self) { drive in
                Menu(DriveNames.floppy(drive, url: model.session.floppies[drive].url)) {
                    DriveMenuContent(model: model, drive: drive)
                }
                .disabled(!model.session.driveStatus.floppyInstalled(drive))
            }
            Section("Hard Disk") {
                HardDiskMenuContent(model: model, includesCD: false, includesActions: false)
            }
            if model.hardDiskMenuEntries.contains(where: { if case .cd = $0 { true } else { false } }) {
                Section("CD-ROM") {
                    CDUnitMenuContent(model: model)
                }
            }
            Section {
                HardDiskMenuActions(model: model)
            }
        }
        CommandGroup(replacing: .help) {
            Button("NP2A-RS Help") { openWindow(id: SceneID.help) }
                .keyboardShortcut("/", modifiers: [.command, .shift])
            Divider()
            Button("Acknowledgements") { openWindow(id: SceneID.acknowledgements) }
            Button("Show ROM Folder in Finder") { model.showROMFolder() }
            // For bug reports: shown in place of the item above while Option is held.
            .modifierKeyAlternate(.option) {
                Button("Copy Diagnostics") {
                    Task { await Diagnostics.copy(model: model) }
                }
            }
        }
    }

    /// A number setting the menu changes, through the shared editor.
    private func machineNumber(_ key: String) -> Binding<Int> {
        Binding(get: { model.settingsEditor.settings[number: key] },
                set: { value in model.setMachineSetting { $0[number: key] = value } })
    }

    /// One bit of XSHIFT (1 SHIFT, 2 CTRL, 4 GRPH).
    private func shiftLock(_ mask: Int) -> Binding<Bool> {
        Binding(get: { model.settingsEditor.settings[number: "XSHIFT"] & mask != 0 },
                set: { on in
                    model.setMachineSetting { settings in
                        let value = settings[number: "XSHIFT"]
                        settings[number: "XSHIFT"] = on ? value | mask : value & ~mask
                    }
                })
    }

    /// What a Send Key item does where its name does not say it all.
    private func sendKeyHelp(_ key: SendableKey) -> Text {
        switch key.name {
        case "CTRL+SHIFT+ESC":
            Text("Open Task Manager in Windows 2000. The Performance tab shows the CPU history.")
        case "CTRL+GRPH+DEL":
            Text("Presses CTRL, GRPH and DEL together, as the Windows version’s Send Ctrl+Alt+Del does. Whether the machine restarts is up to the software it runs; NP2A’s built-in BIOS does not restart on these keys.",
                 comment: "Tooltip of Machine > Send Key > CTRL+GRPH+DEL (PC-98 key legends stay untranslated)")
        case "_":
            Text("Presses SHIFT and the ろ key, which types “_”.",
                 comment: "Tooltip of Machine > Send Key > _ (ろ is the PC-98 key's legend)")
        default:
            Text(verbatim: "")
        }
    }

    private func zoom(_ factor: Double) {
        NotificationCenter.default.post(name: .np2aZoom, object: factor)
    }

    private func slotTitle(_ slot: Int) -> String {
        if let date = model.library.stateDate(slot: slot, kind: model.machineType) {
            return String(localized: "Slot \(slot) – \(date.formatted(date: .abbreviated, time: .shortened))")
        }
        return String(localized: "Slot \(slot) – Empty")
    }

    private func openRecent(_ bookmark: DiskBookmark) {
        guard let url = model.bookmarks.open(bookmark) else {
            model.show(String(localized: "Image Not Found"),
                       String(localized: "“\(bookmark.name)” could not be found."))
            return
        }
        model.open([url])
    }
}

/// The standard About panel with the core version.
enum AboutPanel {
    @MainActor
    static func show() {
        let paragraph = NSMutableParagraphStyle()
        paragraph.alignment = .center
        let credits = NSAttributedString(
            string: "Neko Project II  ·  NP21/W\n" +
                String(localized: "Emulator core: NP2kai \(EmulatorSession.coreVersion)\nNo ROM files are included."),
            attributes: [.font: NSFont.systemFont(ofSize: NSFont.smallSystemFontSize),
                         .paragraphStyle: paragraph,
                         .foregroundColor: NSColor.secondaryLabelColor])
        // The public version already contains the build number.
        NSApp.orderFrontStandardAboutPanel(options: [
            .applicationVersion: NP2AApp.version, .version: "", .credits: credits
        ])
        NSApp.activate()
    }
}

/// Help for VoiceOver in the menus: SwiftUI gives a menu item's help(_:)
/// text to the item as its tooltip only, so NP2A also makes it the item's
/// accessibility help: at launch, and whenever menu tracking begins, in case
/// SwiftUI has made new items since (Machine > Send Key).
enum MenuAccessibilityHelp {
    @MainActor private static var observer: (any NSObjectProtocol)?

    @MainActor
    static func start() {
        update(NSApp.mainMenu)
        // Once SwiftUI has built the menus.
        Task { @MainActor in update(NSApp.mainMenu) }
        guard observer == nil else { return }
        observer = NotificationCenter.default.addObserver(forName: NSMenu.didBeginTrackingNotification, object: nil,
                                                          queue: .main) { _ in
            MainActor.assumeIsolated { update(NSApp.mainMenu) }
        }
    }

    /// Gives every item of menu and its submenus that has a tooltip the same
    /// text as accessibility help.
    @MainActor
    static func update(_ menu: NSMenu?) {
        guard let menu else { return }
        for item in menu.items {
            if let tip = item.toolTip, !tip.isEmpty, item.accessibilityHelp() != tip {
                item.setAccessibilityHelp(tip)
            }
            update(item.submenu)
        }
    }
}
