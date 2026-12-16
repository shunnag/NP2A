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
    let preferences = AppPreferences()
    let library = EmulatorLibrary.standard()
    let bookmarks = BookmarkStore()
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
    /// Machine settings changed since the last reset.
    var resetPending = false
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
    @ObservationIgnored private var activity: (any NSObjectProtocol)?
    @ObservationIgnored private var pasteTask: Task<Void, Never>?
    @ObservationIgnored private var observers: [any NSObjectProtocol] = []
    @ObservationIgnored private var messageTask: Task<Void, Never>?
    @ObservationIgnored private var noticeTask: Task<Void, Never>?

    /// How long a notice stays.
    static let noticeDuration: Duration = .seconds(5)

    init() {
        input = InputController(mapping: KeyMapping(layout: .ansi))
        gamepad = GamepadInput(mode: .joystick)
        renderer = try? MetalScreenRenderer(frameStore: session.frameStore)
        applyPreferences()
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
            try? await session.saveSettings()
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
        input.keyboard.mapping = KeyMapping(layout: preferences.effectiveLayout, conversionKeys: preferences.conversionKeys)
        input.mouseSpeed = preferences.mouseSpeed
        input.clickToCapture = preferences.clickToCapture
        gamepad.mode = preferences.gamepadMode
        session.setAudioVolume(Float(preferences.volume))
        session.setAudioMuted(preferences.isMuted)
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
        confirmReset = true
    }

    func reset() {
        Task {
            do {
                try await session.reset()
                resetPending = false
                changedHardDiskSlots = []
                await refreshDrives()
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
                try await session.saveSettings()
                bookmarks.setMounted(url, slot: .hardDisk(slot), kind: .hardDisk)
                if let url { bookmarks.addRecent(url, kind: .hardDisk) }
                changedHardDiskSlots.insert(slot)
                hardDiskRemoved = url == nil
                await refreshDrives()
                resetPending = true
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
        case cd

        var id: Self { self }
    }

    /// The Hard Disk menu, ordered as in NP2kai's Windows version: the IDE
    /// units (the CD-ROM drive in its unit's place; units set to none are
    /// left out unless they still have an image), then SCSI IDs 0-3.
    var hardDiskMenuEntries: [HardDiskMenuEntry] {
        var entries: [HardDiskMenuEntry] = []
        for unit in 0..<4 {
            if unit == session.cdDrive {
                entries.append(.cd)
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

    func chooseFiles(types: [UTType], message: String) -> [URL] {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = types
        panel.allowsMultipleSelection = true
        panel.canChooseDirectories = false
        panel.message = message
        return panel.runModal() == .OK ? panel.urls : []
    }

    func openDiskImage() {
        let urls = chooseFiles(types: Self.allImageTypes, message: String(localized: "Choose disk images to open."))
        open(urls)
    }

    func chooseFloppy(drive: Int) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.floppyTypes
        panel.message = String(localized: "Choose a floppy disk image for drive \(drive + 1).")
        if panel.runModal() == .OK, let url = panel.url {
            insertFloppy(url, drive: drive)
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
        if panel.runModal() == .OK, let url = panel.url {
            insertCD(url)
        }
    }

    func chooseHardDisk(slot: DiskSlot) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.hardDiskTypes
        panel.message = String(localized: "Choose a hard disk image for \(DriveNames.slot(slot)).")
        if panel.runModal() == .OK, let url = panel.url {
            attachHardDisk(url, slot: slot)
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
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do {
            try png.write(to: url)
        } catch {
            show(error)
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

    /// Paused or No Wait. While the status bar is hidden (or in full
    /// screen), first the notice and the mouse capture hint, which the bar
    /// shows otherwise.
    func windowSubtitle(statusBarShown: Bool) -> String {
        if !statusBarShown {
            if let notice { return notice.summary }
            if input.isMouseCaptured { return String(localized: "Mouse captured. Press ⇧⌘M to release.") }
        }
        if session.runState == .paused { return String(localized: "Paused") }
        if session.speedMode == .noWait { return String(localized: "No Wait") }
        return ""
    }

    // MARK: Status bar

    /// The status bar's message: the notice; else the mouse capture hint,
    /// Paused or a pending reset; else none.
    var statusMessage: StatusMessage? {
        if let notice {
            return StatusMessage(id: notice.id.uuidString, symbol: notice.symbol, title: notice.title,
                                 detail: notice.message.isEmpty ? nil : Notice.singleLine(notice.message),
                                 isProminent: true)
        }
        if input.isMouseCaptured {
            return StatusMessage(id: "mouseCaptured", symbol: "cursorarrow.rays",
                                 title: String(localized: "Mouse captured. Press ⇧⌘M to release."), isProminent: true)
        }
        if isPaused {
            return StatusMessage(id: "paused", symbol: "pause.circle", title: String(localized: "Paused"))
        }
        if resetPending {
            return StatusMessage(id: "resetPending", symbol: "arrow.counterclockwise.circle",
                                 title: String(localized: "Changes take effect when the machine is reset."))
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
            model.updateActivity()
        }
        on(center, NSApplication.didBecomeActiveNotification) { model in
            model.autoResume()
            model.input.keyboard.mapping = KeyMapping(layout: model.preferences.effectiveLayout,
                                                      conversionKeys: model.preferences.conversionKeys)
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
