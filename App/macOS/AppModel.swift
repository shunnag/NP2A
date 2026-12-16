//
// AppModel.swift: the app's state and actions around the emulator session.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Accessibility
import AppKit
import NP2Kit
import Observation
import UniformTypeIdentifiers

/// A notice shown to the user (core messages and errors).
struct Notice: Identifiable, Equatable {
    let id = UUID()
    var title: String
    var message: String
    var isError: Bool
    /// SF Symbol shown with it in the status bar.
    var symbol = "info.circle"

    /// Title and message on one line (window subtitle, VoiceOver).
    var summary: String {
        message.isEmpty ? title : "\(title) — \(Self.singleLine(message))"
    }

    static func singleLine(_ text: String) -> String {
        text.split(whereSeparator: \.isNewline).joined(separator: " ")
    }
}

/// Owns the session and everything around it: presentation, input, files,
/// preferences. Menus, the toolbar and the settings call its actions.
@MainActor
@Observable
final class AppModel {
    let session = EmulatorSession()
    let preferences: AppPreferences
    let library: EmulatorLibrary
    let bookmarks: BookmarkStore
    /// The machine settings the Settings window and the menus edit: one
    /// editor, so that the core has one writer.
    let settingsEditor = MachineSettingsEditor()
    let input: InputController
    let gamepad: GamepadInput
    @ObservationIgnored private(set) var renderer: MetalScreenRenderer?

    /// Modal alert (errors).
    var alert: Notice?
    /// Information shown for a few seconds (post(_:)): in the status bar,
    /// or in the window subtitle while the bar is hidden.
    private(set) var notice: Notice?
    /// Reset confirmation pending.
    var confirmReset = false
    /// Offer to reset after attaching a hard disk.
    var confirmResetAfterAttach = false
    /// New disk sheet.
    var showNewDisk = false
    /// What the machine was last reset with (ResetTracker).
    private(set) var resetTracker = ResetTracker()
    /// Whether the full-screen main window is shown (the View menu's status
    /// bar item does nothing there).
    var isFullScreen = false

    /// View > Hide/Show Status Bar. Full screen shows no status bar, so the
    /// item is disabled there and changes nothing: the windowed preference
    /// stays as it is.
    func toggleStatusBar() {
        guard !isFullScreen else { return }
        preferences.showsStatusBar.toggle()
    }
    /// The main window, for the open and save panels it asks for (sheets
    /// on it).
    @ObservationIgnored weak var mainWindow: NSWindow?
    /// The CD-ROM toolbar button is in the toolbar: the Hard Disk button's
    /// menu leaves the CD-ROM drive to it.
    var isCDToolbarButtonShown = false
    /// For Xcode previews or the self-test: nothing of the person's is read
    /// or written (no window size either).
    let isPreview: Bool
    /// Hard disk images by slot, as configured (np2a.ini): they are opened at
    /// the next reset. Read by refreshDrives().
    private(set) var hardDisks: [DiskSlot: String] = [:]
    /// Configured IDE unit types (IDE1TYPE...IDE4TYPE, also applied at a
    /// reset). Read by refreshDrives().
    private(set) var ideTypes = MachineSettings().ideTypes
    /// Hard disk slots changed since the last reset.
    private(set) var changedHardDiskSlots: Set<DiskSlot> = []
    /// The last hard disk change removed an image (for the reset offer).
    private(set) var hardDiskRemoved = false
    /// What the New Disk sheet creates when it opens.
    var newDiskKind = NewDiskSheet.Kind.floppy
    var startupError: String?
    /// Paused by the app (minimised, inactive, sleep), not by the user.
    @ObservationIgnored private var autoPaused = false
    /// NP2A is in the background (Mute When in the Background).
    @ObservationIgnored private var mutedInBackground = false
    @ObservationIgnored private var activity: (any NSObjectProtocol)?
    @ObservationIgnored private var pasteTask: Task<Void, Never>?
    @ObservationIgnored private var observers: [any NSObjectProtocol] = []
    @ObservationIgnored private var messageTask: Task<Void, Never>?
    @ObservationIgnored private var noticeTask: Task<Void, Never>?

    /// How long a notice stays.
    static let noticeDuration: Duration = .seconds(5)

    /// preview: for Xcode previews, with preferences in memory and a
    /// library in a temporary folder, so that previews never read or write
    /// the app's own.
    init(preview: Bool = false) {
        isPreview = preview
        if preview {
            preferences = AppPreferences(store: MemoryPreferenceStore())
            library = EmulatorLibrary(baseDirectory: FileManager.default.temporaryDirectory
                .appending(path: "NP2A-preview", directoryHint: .isDirectory))
            bookmarks = BookmarkStore(defaults: UserDefaults(suiteName: "NP2A-preview") ?? .standard,
                                      keyPrefix: "NP2A-preview")
        } else {
            preferences = AppPreferences()
            library = EmulatorLibrary.standard()
            bookmarks = BookmarkStore()
        }
        input = InputController(mapping: KeyMapping(layout: .ansi))
        gamepad = GamepadInput(mode: .joystick)
        renderer = try? MetalScreenRenderer(frameStore: session.frameStore)
        applyPreferences()
        input.wheelAdjustHandler = { [weak self] action, steps in
            self?.adjust(action, steps: steps)
        }
        // F12 set to No Wait (Settings > Input).
        input.noWaitHandler = { [weak self] change in
            guard let self else { return }
            switch change {
            case .on: speedMode = .noWait
            case .off: speedMode = .normal
            case .toggle: speedMode = speedMode == .noWait ? .normal : .noWait
            }
        }
    }

    // MARK: Lifecycle

    func start() async {
        guard !session.isRunning else { return }
        do {
            try library.prepare()
        } catch {
            startupError = error.localizedDescription
            return
        }
        // Access to configured hard disks and mounted images must be in
        // place before the core opens them.
        let restored = bookmarks.restoreMounted()
        _ = bookmarks.restoreFile(name: Self.fontFileBookmark)
        do {
            try await session.start(configuration: library.configuration(),
                                    audio: AudioOutput.Options(volume: Float(preferences.volume),
                                                               isMuted: preferences.isMuted))
        } catch {
            startupError = Self.describe(error)
            return
        }
        await moveToOfferedSampleRate()
        if session.audioError != nil {
            post(Notice(title: String(localized: "Audio Unavailable"),
                        message: String(localized: "The emulator runs without sound."), isError: false,
                        symbol: "speaker.slash"))
        }
        for (slot, url) in restored {
            switch slot {
            case .floppy(let drive) where preferences.remountFloppies:
                try? await session.insertFloppy(drive: drive, url: url, readOnly: !BookmarkStore.isWritable(url))
            case .floppy(let drive):
                bookmarks.endAccess(for: .floppy(drive))
                bookmarks.setMounted(nil, slot: slot, kind: .floppy)
            case .cdrom:
                try? await session.setCD(url: url)
            case .hardDisk:
                break
            }
        }
        await refreshDrives()
        await reloadSettings()
        recordReset()
        try? await session.setSavesSettingsOnStop(!preferences.doNotSaveSettings)
        gamepad.start()
        observeSystem()
        watchMessages()
        updateActivity()
    }

    /// If the core runs at a sample rate the Settings window does not offer,
    /// switches to the nearest offered one. The window offers every rate the
    /// core takes, and np2a.ini values outside them are corrected when it is
    /// read, so this only guards against the two lists parting. That takes a
    /// reset, so it is done right after the start, before the drives are
    /// filled.
    private func moveToOfferedSampleRate() async {
        guard let value = try? await session.setting("SampleHz"), let rate = UInt32(value) else { return }
        let offered = MachineSettings.nearestSampleRateChoice(to: rate)
        guard offered != rate else { return }
        do {
            try await session.setSetting("SampleHz", to: String(offered))
            if !preferences.doNotSaveSettings {
                try? await session.saveSettings()
            }
            try await session.reset()
        } catch {
            // The machine runs on at the stored rate.
        }
    }

    /// Saves settings and stops the core (np2a.ini is written on stop).
    func shutdown() async {
        pasteTask?.cancel()
        messageTask?.cancel()
        noticeTask?.cancel()
        gamepad.stop()
        input.focusLost()
        await session.stop()
        bookmarks.endAllAccess()
        endActivity()
    }

    func applyPreferences() {
        renderer?.filter = preferences.filter
        renderer?.aspect = preferences.aspect
        input.keyboard.mapping = keyMapping
        input.mouseSpeed = preferences.mouseSpeed
        input.clickToCapture = preferences.clickToCapture
        input.wheelAction = preferences.wheelAction
        input.modifiedWheelAction = preferences.modifiedWheelAction
        gamepad.mode = preferences.gamepadMode
        session.setAudioVolume(Float(preferences.volume))
        session.setAudioMuted(preferences.isMuted || (mutedInBackground && preferences.muteWhenInactive))
    }

    private var keyMapping: KeyMapping {
        KeyMapping(layout: preferences.effectiveLayout, conversionKeys: preferences.conversionKeys,
                   f12: preferences.f12Key, swapsPageKeys: preferences.swapPageKeys)
    }

    /// The volume and mouse speed wheel actions (NP2kai for Windows: 2 % of
    /// the volume a notch; the mouse speed in steps).
    private func adjust(_ action: WheelAction, steps: Int) {
        switch action {
        case .volume:
            preferences.volume = min(1, max(0, preferences.volume + 0.02 * Double(steps)))
        case .mouseSpeed:
            preferences.mouseSpeed = min(4, max(0.25, preferences.mouseSpeed * pow(1.25, Double(steps))))
        case .none, .cursorKeys, .rollKeys:
            return
        }
        applyPreferences()
    }

    // MARK: Machine settings

    /// Changes that wait for the next reset: settings that take effect at
    /// a reset and hard disk images that differ from what the machine was
    /// reset with (undoing a change clears it).
    var pendingResetChanges: [String] {
        resetTracker.pending(settings: settingsEditor.applied.values, images: imagesBySlotName)
    }

    var resetPending: Bool { !pendingResetChanges.isEmpty }

    private var imagesBySlotName: [String: String] {
        Dictionary(uniqueKeysWithValues: hardDisks.map { ("\($0.key)", $0.value) })
    }

    /// The machine started or was reset with the settings and images it
    /// has now.
    private func recordReset() {
        guard settingsEditor.isLoaded else { return }
        resetTracker.machineWasReset(settings: settingsEditor.applied.values, images: imagesBySlotName)
    }

    /// Reads the machine settings from the core into the shared editor.
    func reloadSettings() async {
        await settingsEditor.load(session)
    }

    /// Writes the edited machine settings; a reset is pending only if one
    /// of them takes effect at a reset (the others apply at once). With Do
    /// Not Save Settings, np2a.ini is not written.
    func commitSettings() async {
        do {
            let before = settingsEditor.applied.values
            let keys = try await settingsEditor.commit(to: session, save: !preferences.doNotSaveSettings)
            guard !keys.isEmpty else { return }
            resetTracker.wrote(keys, before: before)
            await refreshDrives()
        } catch {
            show(error)
            await reloadSettings()
        }
    }

    /// Changes a machine setting from a menu, through the shared editor.
    func setMachineSetting(_ change: (inout MachineSettings) -> Void) {
        change(&settingsEditor.settings)
        Task { await commitSettings() }
    }

    /// Sets the CPUID settings of a CPU type (Machine pane).
    func applyCPUPreset(_ index: Int) async {
        do {
            try await session.applyCPUPreset(index)
            if !preferences.doNotSaveSettings {
                try await session.saveSettings()
            }
        } catch {
            show(error)
        }
        await reloadSettings()
    }

    /// Sets the date and time of the calendar (Machine pane).
    func setCalendar(_ date: EmulatorDateTime) async {
        do {
            try await session.setCalendar(date)
            if !preferences.doNotSaveSettings {
                try await session.saveSettings()
            }
        } catch {
            show(error)
        }
        await reloadSettings()
    }

    /// Whether np2a.ini is written when settings change and at quit.
    func applySaveSettings() {
        Task { try? await session.setSavesSettingsOnStop(!preferences.doNotSaveSettings) }
    }

    // MARK: Font file

    static let fontFileBookmark = "fontFile"

    /// Chooses the font file the core reads (fontfile) and keeps access to
    /// it across launches.
    /// From the Settings window: the panel is a sheet on it (window).
    func chooseFontFile(from window: NSWindow?) {
        let panel = NSOpenPanel()
        panel.message = String(localized: "Choose a font file.")
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        present(panel, on: window) { [weak self] urls in
            guard let self, let url = urls.first else { return }
            bookmarks.setFile(url, name: Self.fontFileBookmark)
            settingsEditor.settings[text: "fontfile"] = url.path(percentEncoded: false)
        }
    }

    /// Reads font.rom from the ROM folder again (fontfile empty).
    func useROMFolderFont() {
        bookmarks.setFile(nil, name: Self.fontFileBookmark)
        if !settingsEditor.settings[text: "fontfile"].isEmpty {
            settingsEditor.settings[text: "fontfile"] = ""
        }
    }

    // MARK: Run state

    var isRunning: Bool { session.runState == .running }
    var isPaused: Bool { session.runState == .paused }

    func togglePause() {
        autoPaused = false
        session.togglePause()
        updateActivity()
    }

    func requestReset() {
        if preferences.confirmReset {
            confirmReset = true
        } else {
            reset()
        }
    }

    func reset() {
        Task {
            do {
                try await session.reset()
                changedHardDiskSlots = []
                await refreshDrives()
                // The BIOS writes the memory switches and the calendar
                // offset follows the guest's clock.
                await reloadSettings()
                recordReset()
            } catch {
                show(error)
            }
        }
    }

    var speedMode: SpeedMode {
        get { session.speedMode }
        set { session.speedMode = newValue }
    }

    // MARK: Disks

    /// Opens images from Open, drag and drop or Finder: floppies go to the
    /// first empty drive, hard disks are attached to the first IDE slot
    /// (with an offer to reset), CD images go to the CD-ROM drive.
    func open(_ urls: [URL]) {
        var nextDrive = firstEmptyDrive()
        for url in urls {
            switch DiskImageKind.detect(url) {
            case .floppy:
                insertFloppy(url, drive: nextDrive)
                nextDrive = min(nextDrive + 1, 3)
            case .hardDisk:
                attachHardDisk(url, slot: .ide(0))
            case .cdrom:
                insertCD(url)
            case nil:
                show(String(localized: "Unsupported File"),
                     String(localized: "“\(url.lastPathComponent)” is not a disk image NP2A can use."))
            }
        }
    }

    func firstEmptyDrive() -> Int {
        session.floppies.firstIndex { $0.isEmpty } ?? 0
    }

    func insertFloppy(_ url: URL, drive: Int, readOnly: Bool = false) {
        bookmarks.beginAccess(url, for: .floppy(drive))
        let writable = BookmarkStore.isWritable(url)
        Task {
            do {
                try await session.insertFloppy(drive: drive, url: url, readOnly: readOnly || !writable)
                bookmarks.addRecent(url, kind: .floppy)
                bookmarks.setMounted(url, slot: .floppy(drive), kind: .floppy)
            } catch {
                bookmarks.endAccess(for: .floppy(drive))
                show(error)
            }
        }
    }

    func insertRecent(_ bookmark: DiskBookmark, drive: Int) {
        guard let url = bookmarks.open(bookmark, for: .floppy(drive)) else {
            show(String(localized: "Image Not Found"),
                 String(localized: "“\(bookmark.name)” could not be found."))
            return
        }
        insertFloppy(url, drive: drive)
    }

    func ejectFloppy(_ drive: Int) {
        Task {
            do {
                try await session.ejectFloppy(drive: drive)
            } catch {
                show(error)
            }
            bookmarks.endAccess(for: .floppy(drive))
            bookmarks.setMounted(nil, slot: .floppy(drive), kind: .floppy)
        }
    }

    /// Re-inserts the disk with the other write protection.
    func toggleWriteProtect(_ drive: Int) {
        let state = session.floppies[drive]
        guard let url = state.url else { return }
        let protect = !state.isReadOnly
        if !protect && !BookmarkStore.isWritable(url) {
            show(String(localized: "Read-Only Image"),
                 String(localized: "“\(url.lastPathComponent)” cannot be written to."))
            return
        }
        Task {
            do {
                try await session.perform { core in
                    try core.ejectFloppy(drive: drive)
                    try core.insertFloppy(drive: drive, url: url, readOnly: protect)
                }
            } catch {
                show(error)
            }
        }
    }

    func attachHardDisk(_ url: URL?, slot: DiskSlot) {
        if let url {
            bookmarks.beginAccess(url, for: .hardDisk(slot))
        } else {
            bookmarks.endAccess(for: .hardDisk(slot))
        }
        Task {
            do {
                try await session.setHardDisk(slot, url: url)
                if !preferences.doNotSaveSettings {
                    try await session.saveSettings()
                }
                bookmarks.setMounted(url, slot: .hardDisk(slot), kind: .hardDisk)
                if let url { bookmarks.addRecent(url, kind: .hardDisk) }
                changedHardDiskSlots.insert(slot)
                hardDiskRemoved = url == nil
                await refreshDrives()
                confirmResetAfterAttach = true
            } catch {
                show(error)
            }
        }
    }

    /// Attaches a recent hard disk image to a slot.
    func attachRecentHardDisk(_ bookmark: DiskBookmark, slot: DiskSlot) {
        guard let url = bookmarks.open(bookmark, for: .hardDisk(slot)) else {
            show(String(localized: "Image Not Found"),
                 String(localized: "“\(bookmark.name)” could not be found."))
            return
        }
        attachHardDisk(url, slot: slot)
    }

    /// Reads the configured hard disk images and IDE unit types from the
    /// core (after the start, a hard disk change, a reset and a settings
    /// change).
    func refreshDrives() async {
        guard session.isRunning else { return }
        var disks: [DiskSlot: String] = [:]
        for slot in Self.hardDiskSlots {
            if let path = try? await session.hardDiskPath(slot) {
                disks[slot] = path
            }
        }
        if hardDisks != disks { hardDisks = disks }
        if let values = try? await session.settings(DiskSlot.ideTypeKeys) {
            let types = MachineSettings(values: values).ideTypes
            if ideTypes != types { ideTypes = types }
        }
    }

    static let hardDiskSlots: [DiskSlot] = [.ide(0), .ide(1), .ide(2), .ide(3), .scsi(0), .scsi(1), .scsi(2), .scsi(3)]

    /// An entry of the Hard Disk menu.
    enum HardDiskMenuEntry: Hashable, Identifiable {
        case hardDisk(DiskSlot)
        /// The CD-ROM drive, in IDE unit unit.
        case cd(unit: Int)

        var id: Self { self }
    }

    /// The Hard Disk menu, ordered as in NP2kai's Windows version: the IDE
    /// units (the CD-ROM drive in its unit's place; units set to none are
    /// left out unless they still have an image), then SCSI IDs 0-3.
    var hardDiskMenuEntries: [HardDiskMenuEntry] {
        var entries: [HardDiskMenuEntry] = []
        for unit in 0..<4 {
            if unit == session.cdDrive {
                entries.append(.cd(unit: unit))
            } else if ideTypes[unit] == .hardDisk || hardDisks[.ide(unit)] != nil {
                entries.append(.hardDisk(.ide(unit)))
            }
        }
        return entries + (0..<4).map { .hardDisk(.scsi($0)) }
    }

    /// The attached hard disk images, one line per slot ("IDE #0: name").
    var hardDiskSummary: [String] {
        hardDiskMenuEntries.compactMap { entry in
            guard case .hardDisk(let slot) = entry, let path = hardDisks[slot] else { return nil }
            return DriveNames.slot(slot, path: path)
        }
    }

    /// Title of the offer to reset after a hard disk change.
    var hardDiskResetTitle: String {
        hardDiskRemoved ? String(localized: "Reset to remove the hard disk?")
                        : String(localized: "Reset to use the new hard disk?")
    }

    func insertCD(_ url: URL?) {
        guard session.cdDrive != nil else {
            show(String(localized: "No CD-ROM Drive"),
                 String(localized: "Set an IDE unit to CD-ROM in Settings > Drives, then reset the machine."))
            return
        }
        if let url {
            bookmarks.beginAccess(url, for: .cdrom)
        }
        Task {
            do {
                try await session.setCD(url: url)
                bookmarks.setMounted(url, slot: .cdrom, kind: .cdrom)
                if let url { bookmarks.addRecent(url, kind: .cdrom) } else { bookmarks.endAccess(for: .cdrom) }
            } catch {
                show(error)
            }
        }
    }

    // MARK: Panels

    static var floppyTypes: [UTType] { types(DiskImageKind.floppyExtensions) }
    static var hardDiskTypes: [UTType] { types(DiskImageKind.hardDiskExtensions) }
    static var cdTypes: [UTType] { types(DiskImageKind.cdromExtensions) }
    static var allImageTypes: [UTType] { floppyTypes + hardDiskTypes + cdTypes }

    static func types(_ extensions: [String]) -> [UTType] {
        extensions.compactMap { UTType(filenameExtension: $0, conformingTo: .data) }
    }

    /// Runs an open or save panel as a sheet on window (by default the
    /// main window, where the menus, the toolbar and the drives act), or as
    /// a window of its own where that window is not on screen or already
    /// shows a sheet; then calls done with the chosen URLs (none when
    /// cancelled).
    func present(_ panel: NSSavePanel, on window: NSWindow? = nil, done: @escaping @MainActor ([URL]) -> Void) {
        let urls = { (panel: NSSavePanel) -> [URL] in
            if let open = panel as? NSOpenPanel { return open.urls }
            return panel.url.map { [$0] } ?? []
        }
        if let host = window ?? mainWindow, host.isVisible, !host.isMiniaturized, host.attachedSheet == nil {
            panel.beginSheetModal(for: host) { response in
                MainActor.assumeIsolated { done(response == .OK ? urls(panel) : []) }
            }
        } else {
            done(panel.runModal() == .OK ? urls(panel) : [])
        }
    }

    func openDiskImage() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.allImageTypes
        panel.allowsMultipleSelection = true
        panel.canChooseDirectories = false
        panel.message = String(localized: "Choose disk images to open.")
        present(panel) { [weak self] urls in self?.open(urls) }
    }

    func chooseFloppy(drive: Int) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.floppyTypes
        panel.message = String(localized: "Choose a floppy disk image for drive \(drive + 1).")
        present(panel) { [weak self] urls in
            if let url = urls.first { self?.insertFloppy(url, drive: drive) }
        }
    }

    /// Inserts a recent CD-ROM image.
    func insertRecentCD(_ bookmark: DiskBookmark) {
        guard let url = bookmarks.open(bookmark, for: .cdrom) else {
            show(String(localized: "Image Not Found"),
                 String(localized: "“\(bookmark.name)” could not be found."))
            return
        }
        insertCD(url)
    }

    /// Opens the New Disk sheet for a floppy or a hard disk.
    func showNewDisk(_ kind: NewDiskSheet.Kind) {
        newDiskKind = kind
        showNewDisk = true
    }

    func chooseCD() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.cdTypes
        panel.message = String(localized: "Choose a CD-ROM image.")
        present(panel) { [weak self] urls in
            if let url = urls.first { self?.insertCD(url) }
        }
    }

    /// window: the Settings window, when its Drives pane asks.
    func chooseHardDisk(slot: DiskSlot, from window: NSWindow? = nil) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.hardDiskTypes
        panel.message = String(localized: "Choose a hard disk image for \(DriveNames.slot(slot)).")
        present(panel, on: window) { [weak self] urls in
            if let url = urls.first { self?.attachHardDisk(url, slot: slot) }
        }
    }

    // MARK: States

    func saveState(slot: Int) {
        let url = library.stateURL(slot: slot)
        Task {
            do {
                try await session.saveState(to: url)
                post(Notice(title: String(localized: "State Saved"),
                            message: String(localized: "Saved to slot \(slot)."), isError: false,
                            symbol: "checkmark.circle"))
            } catch {
                show(error)
            }
        }
    }

    func loadState(slot: Int) {
        let url = library.stateURL(slot: slot)
        Task {
            do {
                try await session.loadState(from: url)
                await refreshDrives()
            } catch {
                show(error)
            }
        }
    }

    // MARK: Screen

    func screenshot() -> CGImage? {
        renderer?.screenshot() ?? session.frameStore.makeCGImage()
    }

    func copyScreen() {
        guard let image = screenshot() else { return }
        let pasteboard = NSPasteboard.general
        pasteboard.clearContents()
        pasteboard.writeObjects([NSImage(cgImage: image, size: .zero)])
    }

    func saveScreenshot() {
        guard let image = screenshot(), let png = FrameImage.pngData(image) else { return }
        let panel = NSSavePanel()
        panel.allowedContentTypes = [.png]
        let stamp = Date.now.formatted(.iso8601.year().month().day().time(includingFractionalSeconds: false))
            .replacingOccurrences(of: ":", with: ".")
        panel.nameFieldStringValue = "NP2A \(stamp).png"
        present(panel) { [weak self] urls in
            guard let url = urls.first else { return }
            do {
                try png.write(to: url)
            } catch {
                self?.show(error)
            }
        }
    }

    // MARK: Keyboard

    func sendKey(_ key: SendableKey) {
        Task { await input.keyboard.tap(key.code, modifiers: key.modifiers) }
    }

    var canPaste: Bool {
        NSPasteboard.general.string(forType: .string) != nil && isRunning
    }

    func pasteText() {
        guard let text = NSPasteboard.general.string(forType: .string) else { return }
        pasteTask?.cancel()
        pasteTask = Task { await input.keyboard.type(text) }
    }

    // MARK: Messages and errors

    private func watchMessages() {
        messageTask?.cancel()
        messageTask = Task { [weak self] in
            while !Task.isCancelled {
                guard let self else { return }
                if alert == nil, let message = session.takePendingMessage() {
                    let notice = Notice(title: message.title.isEmpty ? String(localized: "NP2A") : message.title,
                                        message: message.text, isError: message.level == .error)
                    if message.level == .info { post(notice) } else { alert = notice }
                }
                try? await Task.sleep(for: .milliseconds(200))
            }
        }
    }

    /// Shows a notice for noticeDuration and has VoiceOver read it.
    func post(_ notice: Notice) {
        self.notice = notice
        AccessibilityNotification.Announcement(notice.summary).post()
        noticeTask?.cancel()
        noticeTask = Task { [weak self] in
            try? await Task.sleep(for: Self.noticeDuration)
            guard !Task.isCancelled, let self, self.notice?.id == notice.id else { return }
            self.notice = nil
        }
    }

    func show(_ title: String, _ message: String) {
        alert = Notice(title: title, message: message, isError: true)
    }

    func show(_ error: any Error) {
        show(String(localized: "The operation could not be completed."), Self.describe(error))
    }

    static func describe(_ error: any Error) -> String {
        switch error {
        case let error as EmulatorError:
            switch error {
            case .invalidArgument: String(localized: "The emulator rejected the request (invalid argument).")
            case .invalidState: String(localized: "The emulator is not ready for this request.")
            case .io: String(localized: "The file could not be read or written.")
            case .failed: String(localized: "The emulator reported an error.")
            }
        case let error as EmulatorSessionError:
            switch error {
            case .notRunning: String(localized: "The emulator is not running.")
            case .alreadyRunning: String(localized: "The emulator is already running.")
            case .cancelled: String(localized: "The emulator stopped before the request ran.")
            }
        default:
            error.localizedDescription
        }
    }

    // MARK: Title

    var windowTitle: String {
        if let name = session.floppies.first(where: { !$0.isEmpty })?.url?.deletingPathExtension().lastPathComponent {
            return name
        }
        return "NP2A"
    }

    /// While the status bar is hidden (or in full screen): the notice, the
    /// mouse capture hint, Paused, No Wait or a pending reset. With the bar
    /// shown, nothing: the bar shows them.
    func windowSubtitle(statusBarShown: Bool) -> String {
        // The status bar shows all of these; the subtitle must not repeat
        // them.
        guard !statusBarShown else { return "" }
        if let notice { return notice.summary }
        if input.isMouseCaptured { return String(localized: "Mouse captured. Press ⇧⌘M to release.") }
        if session.runState == .paused { return String(localized: "Paused") }
        if session.speedMode == .noWait { return String(localized: "No Wait") }
        if resetPending { return String(localized: "Changes take effect when the machine is reset.") }
        return ""
    }

    // MARK: Status bar

    /// The status bar's message: the notice; else the mouse capture hint,
    /// Paused, No Wait or a pending reset; else none.
    var statusMessage: StatusMessage? {
        if let notice {
            return StatusMessage(id: notice.id.uuidString, symbol: notice.symbol, title: notice.title,
                                 detail: notice.message.isEmpty ? nil : Notice.singleLine(notice.message),
                                 isProminent: true)
        }
        if input.isMouseCaptured {
            return StatusMessage(id: "mouseCaptured", symbol: "cursorarrow.rays",
                                 title: String(localized: "Mouse captured. Press ⇧⌘M to release."),
                                 shortTitle: String(localized: "⇧⌘M releases the mouse"), isProminent: true)
        }
        if isPaused {
            return StatusMessage(id: "paused", symbol: "pause.circle", title: String(localized: "Paused"))
        }
        if session.speedMode == .noWait {
            return StatusMessage(id: "noWait", symbol: "hare", title: String(localized: "No Wait"))
        }
        if resetPending {
            return StatusMessage(id: "resetPending", symbol: "arrow.counterclockwise.circle",
                                 title: String(localized: "Changes take effect when the machine is reset."),
                                 shortTitle: String(localized: "Reset to apply changes"))
        }
        return nil
    }

    // MARK: System events

    private func observeSystem() {
        let center = NotificationCenter.default
        let workspace = NSWorkspace.shared.notificationCenter
        func on(_ center: NotificationCenter, _ name: Notification.Name, _ action: @escaping @MainActor (AppModel) -> Void) {
            observers.append(center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated {
                    if let self { action(self) }
                }
            })
        }
        on(center, NSApplication.didResignActiveNotification) { model in
            if model.preferences.pauseWhenInactive { model.autoPause() }
            model.mutedInBackground = true
            model.applyPreferences()
            model.updateActivity()
        }
        on(center, NSApplication.didBecomeActiveNotification) { model in
            model.autoResume()
            model.mutedInBackground = false
            // applyPreferences reads the keyboard layout again.
            model.applyPreferences()
            model.updateActivity()
        }
        on(center, NSWindow.didMiniaturizeNotification) { model in
            if model.preferences.pauseWhenMinimized { model.autoPause() }
        }
        on(center, NSWindow.didDeminiaturizeNotification) { model in
            model.autoResume()
        }
        on(workspace, NSWorkspace.willSleepNotification) { model in
            model.autoPause()
        }
        on(workspace, NSWorkspace.didWakeNotification) { model in
            model.autoResume()
        }
    }

    private func autoPause() {
        guard session.runState == .running else { return }
        session.pause()
        autoPaused = true
        updateActivity()
    }

    private func autoResume() {
        guard autoPaused, session.runState == .paused else { return }
        autoPaused = false
        session.resume()
        updateActivity()
    }

    /// Keeps the display awake only while the emulator runs in the
    /// foreground.
    func updateActivity() {
        let wanted = session.runState == .running && NSApp.isActive
        if wanted, activity == nil {
            activity = ProcessInfo.processInfo.beginActivity(
                options: [.userInitiated, .idleDisplaySleepDisabled],
                reason: "Emulator running")
        } else if !wanted {
            endActivity()
        }
    }

    private func endActivity() {
        if let activity {
            ProcessInfo.processInfo.endActivity(activity)
        }
        activity = nil
    }
}
