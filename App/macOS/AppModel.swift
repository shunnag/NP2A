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
    /// Something went wrong, though NP2A carries on (a state it could not
    /// resume from, no sound): the status bar shows it in the warning
    /// colour and for longer.
    var isWarning = false
    /// Buttons an alert offers besides OK.
    var actions: [NoticeAction] = []

    /// Shown in the warning colour and for warningDuration.
    var isFailure: Bool { isError || isWarning }

    static func == (a: Notice, b: Notice) -> Bool { a.id == b.id }

    /// Title and message on one line (window subtitle, VoiceOver).
    var summary: String {
        message.isEmpty ? title : "\(title) — \(Self.singleLine(message))"
    }

    /// The lines joined with a space, but none after a full-width sentence
    /// end (Japanese 。), which takes none.
    static func singleLine(_ text: String) -> String {
        var result = ""
        for line in text.split(whereSeparator: \.isNewline) {
            if let last = result.last, !"。！？」』）".contains(last) {
                result += " "
            }
            result += line
        }
        return result
    }
}

/// Sentences of one paragraph joined as the language joins them: with a
/// space between them in English, without one in Japanese (the joiner is a
/// localized string). Empty parts are left out.
func joinedSentences(_ parts: [String]) -> String {
    parts.filter { !$0.isEmpty }.reduce("") { text, sentence in
        text.isEmpty ? sentence
            : String(localized: "\(text) \(sentence)",
                     comment: "Joins two sentences of one paragraph: a space between them in English, none in Japanese. Keep both arguments, in order.")
    }
}

/// Why NP2A cannot open a configured hard disk image
/// (AppModel.hardDiskProblem).
enum HardDiskProblem: Equatable {
    /// The file is gone from where NP2A could open it before, or from a
    /// folder NP2A can read.
    case notFound
    /// NP2A has no access to the file (a path from imported settings comes
    /// without the access that choosing the file gives), or the file is not
    /// there: the sandbox does not tell which.
    case noAccess

    /// Short, for menus.
    var title: String {
        switch self {
        case .notFound: String(localized: "File not found")
        case .noAccess: String(localized: "No access to the file")
        }
    }

    /// What happened and what to do (help tags, the Drives pane, alerts).
    var help: String {
        switch self {
        case .notFound:
            String(localized: "The file was moved or deleted. Choose it again where it is now.")
        case .noAccess:
            String(localized: "NP2A has no access to the file, or it is no longer there. A file named in imported settings must be chosen once in NP2A before NP2A can open it.")
        }
    }
}

/// A button of an alert (Notice.actions).
struct NoticeAction: Identifiable, Sendable {
    let id = UUID()
    var title: String
    var perform: @MainActor @Sendable () -> Void
}

/// Owns the session and everything around it: presentation, input, files,
/// preferences. Menus, the toolbar and the settings call its actions.
@MainActor
@Observable
final class AppModel {
    let session = EmulatorSession()
    /// The Settings layout test presents a snapshot without starting a second machine.
    var previewRSStatus: RSStatus?
    var rsDisplayStatus: RSStatus? { isPreview ? previewRSStatus ?? session.rsStatus : session.rsStatus }
    private(set) var isSwitchingRSBackend = false
    let preferences: AppPreferences
    #if NP2A_SPARKLE
    let updates: SoftwareUpdates?
    #endif
    let library: EmulatorLibrary
    let bookmarks: BookmarkStore
    /// The SoundFont, one for both machine types.
    let soundFonts: SoundFontStore
    var soundFontProgress: StandardSoundFont.Progress?
    var soundFontProblem: String?
    var isChangingSoundFont = false
    @ObservationIgnored var soundFontDownload: Task<Void, Never>?
    /// Byte count when a running machine first acquired a MIDI port.
    /// The guest can start using it immediately, even with Settings closed.
    var midiConnectionStart: UInt64?
    /// The machine settings the Settings window and the menus edit: one
    /// editor, so that the core has one writer.
    let settingsEditor: MachineSettingsEditor
    @ObservationIgnored private var settingsWriter: Task<Bool, Never>?
    let input: InputController
    let gamepad: GamepadInput
    @ObservationIgnored private(set) var renderer: MetalScreenRenderer?

    /// Modal alert (errors). One at a time: presentAlert(_:) holds the
    /// others back until the window is free (isFreeForAlert).
    var alert: Notice? {
        didSet {
            if alert == nil, !queuedAlerts.isEmpty { showQueuedAlerts() }
        }
    }
    @ObservationIgnored private var queuedAlerts: [Notice] = []
    /// Shows the queued alerts in turn (showQueuedAlerts()).
    @ObservationIgnored private var alertQueueTask: Task<Void, Never>?
    /// Alert buttons and hard disk changes still at work (perform(_:),
    /// attachHardDisk): no alert comes up meanwhile.
    @ObservationIgnored private var alertBlockers = 0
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
    /// Counts the starts and resets of the machine, for views that show
    /// what the core derives at a reset (the calendar).
    private(set) var resetCount = 0 {
        didSet { windows2000Changes.removeAll() }
    }
    /// Also show Reset Now under Machine when its Windows sheet only
    /// changed a board or a drive. The reset tracker decides what is pending.
    private(set) var windows2000Changes: Set<String> = []
    /// Access to the shared folder (Hostdrv) in effect: nil while it is not
    /// shared, or NP2A has no bookmark of the folder hdrvroot names.
    private(set) var sharedFolderAccess: BookmarkStore.FolderAccess?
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
    let windowsLaunch: RSWindows2000Launch?
    @ObservationIgnored private var launchDisk: RSBootDiskLock?
    /// The machine type NP2A runs (AppPreferences.machineMode): the one the
    /// session, the settings, the drives and the state slots are of. It
    /// changes only through switchMachineType(to:).
    private(set) var machineType: CoreKind
    /// What the machine type has: the panes and menus show the rest
    /// disabled, with the machine type that has it.
    var catalog: CoreCatalog { CoreCatalog(machineType) }
    /// A switch of machine type is under way (MachineTypeSwitch).
    private(set) var isSwitchingMachineType = false
    /// The launch's start() is under way (see start()).
    private(set) var isStartingAtLaunch = false
    /// Whether the machine-type controls take a choice.
    var machineTypeControlsEnabled: Bool {
        MachineTypeSwitch.controlsEnabled(switchInProgress: isSwitchingMachineType || isStartingAtLaunch
                                          || isChangingSoundFont || isSwitchingRSBackend)
    }
    /// The gamepad, the system observers and the watch over the core's
    /// messages are set up (once, at the first machine that starts).
    @ObservationIgnored private var servicesStarted = false
    /// The self-test: starting this machine type fails, as when the library
    /// cannot be prepared, to try the way out of a failed start.
    @ObservationIgnored var failsToStart: CoreKind?
    /// The self-test: answers the questions NP2A asks in alerts (runAlert)
    /// in place of the person, given each alert and the window it would be
    /// a sheet on (nil: none, a window of its own).
    @ObservationIgnored var answerQuestion: ((NSAlert, NSWindow?) -> NSApplication.ModalResponse)?
    /// The machine type question is up (chooseMachineType): another choice
    /// waits for it.
    @ObservationIgnored private var isAskingMachineType = false
    /// AppKit file panels outlive SwiftUI's settings tabs. A folder or
    /// image chosen for one machine must never be given to its successor.
    @ObservationIgnored private var machinePanels: Set<NSSavePanel> = []
    /// Hard disk images by slot, as configured (np2a.ini): they are opened at
    /// the next reset. Read by refreshDrives().
    private(set) var hardDisks: [DiskSlot: String] = [:]
    /// Configured IDE unit types (IDE1TYPE...IDE4TYPE, also applied at a
    /// reset). Read by refreshDrives().
    private(set) var ideTypes: [IDEDeviceType]
    /// Configured hard disk images NP2A cannot open (refreshDrives()).
    private(set) var hardDiskProblems: [DiskSlot: HardDiskProblem] = [:]
    #if DEBUG
    /// For previews, which start no machine: the MIDI output to show.
    var midiDisplayForPreview: MIDIDisplay?
    #endif
    /// Images the core could not open at the last start or reset, by slot
    /// name (CoreMessage.hardDiskNotOpened; ResetTracker.imageNotOpened).
    @ObservationIgnored private var unopenedHardDisks: [String: String] = [:]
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
    /// Reserve slots across separate Finder requests while the core is
    /// still applying the previous batch of images.
    @ObservationIgnored private var openingImages: Set<MountSlot> = []

    /// How long a notice stays.
    static let noticeDuration: Duration = .seconds(5)
    /// How long a notice of a failure stays (Notice.isFailure).
    static let warningDuration: Duration = .seconds(10)

    /// preview: for Xcode previews and the self-test, with preferences and
    /// bookmarks in memory and a library in a temporary folder (or the one
    /// given: the self-test's base directory), so that they never read or
    /// write the app's own; machineType: the machine type such a model
    /// starts as (by default the PC-9821 one). The app's own model starts as
    /// the machine type the preferences name.
    init(preview: Bool = false, library previewLibrary: EmulatorLibrary? = nil, machineType previewMachine: CoreKind? = nil,
         windows: RSWindows2000Launch? = nil) {
        isPreview = preview
        windowsLaunch = windows
        #if NP2A_SPARKLE
        updates = preview ? nil : SoftwareUpdates()
        #endif
        if preview || windows != nil {
            preferences = AppPreferences(store: MemoryPreferenceStore())
            if let windows {
                preferences.machineMode = .pc9821
                preferences.clickToCapture = false
                preferences.seamlessMouse = windows.seamless
                if windows.mouseWheel { preferences.wheelAction = .seamlessWheel }
                preferences.isMuted = windows.audio == .off
                preferences.doNotSaveSettings = true
                preferences.resume = false
            } else if let previewMachine {
                preferences.machineMode = previewMachine
            }
            library = windows?.library ?? previewLibrary ?? EmulatorLibrary(baseDirectory: FileManager.default.temporaryDirectory
                .appending(path: "NP2A-preview", directoryHint: .isDirectory))
            bookmarks = BookmarkStore(defaults: MemoryPreferenceStore(), keyPrefix: "NP2A-preview",
                                      machine: preferences.machineMode)
            soundFonts = SoundFontStore(defaults: MemoryPreferenceStore(), keyPrefix: "NP2A-preview",
                                         standard: StandardSoundFont(baseDirectory: library.baseDirectory))
        } else {
            preferences = AppPreferences()
            library = EmulatorLibrary.standard()
            bookmarks = BookmarkStore(machine: preferences.machineMode)
            soundFonts = SoundFontStore(standard: StandardSoundFont(baseDirectory: library.baseDirectory))
        }
        machineType = preferences.machineMode
        settingsEditor = MachineSettingsEditor(kind: preferences.machineMode)
        ideTypes = CoreCatalog(preferences.machineMode).appDefaults.ideTypes
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .ansi))
        input = InputController(keyboard: keyboard)
        gamepad = GamepadInput(keyboard: keyboard)
        renderer = try? MetalScreenRenderer(frameStore: session.frameStore)
        if !preview {
            DriveNames.machineType = machineType
        }
        applyPreferences()
        input.wheelAdjustHandler = { [weak self] action, steps in
            self?.adjust(action, steps: steps)
        }
        input.interactionHandler = { [weak session] in session?.resumeOnInput() }
        // F12 set to No Wait (Settings > Input).
        input.noWaitHandler = { [weak self] change in
            guard let self else { return }
            switch change {
            case .on: speedMode = .noWait
            case .off: speedMode = .normal
            case .toggle: speedMode = speedMode == .normal ? .noWait : .normal
            }
        }
    }

    // MARK: Lifecycle

    /// Starts the machine of the machine type the preferences name, at
    /// launch. A PC-9801 machine that does not start says so in an alert
    /// that offers the PC-9821 machine (the PC-9821 machine, as ever, shows
    /// the error in the window).
    func start(holding disk: RSBootDiskLock? = nil) async {
        guard !session.isRunning, !isStartingAtLaunch else { return }
        guard (windowsLaunch == nil) == (disk == nil) else {
            startupError = RSWindows2000Launch.Failure.configuration.localizedDescription
            return
        }
        launchDisk = disk
        // A switch must not start the other machine while this one starts
        // (startMachine is not re-entrant): the controls wait for it.
        isStartingAtLaunch = true
        let started = await startMachine(atLaunch: true)
        if !started && startupError == nil {
            // The user chose to leave the resume file for the fmgen build.
            NSApp.terminate(nil)
            return
        }
        isStartingAtLaunch = false
        if !started && machineType != .pc9821 {
            presentStartFailure(offering: .pc9821, switchingBack: false)
        }
    }

    /// Starts the machine of machineType. atLaunch: a state kept at the last
    /// quit may be resumed; a switch of machine type never reads or removes
    /// a resume file. Returns false on a startup error (startupError) or
    /// when the user quits to resume with the fmgen build.
    @discardableResult
    private func startMachine(atLaunch: Bool) async -> Bool {
        midiConnectionStart = nil
        startupError = nil
        let kind = machineType
        do {
            try library.prepare()
            if failsToStart == kind {
                throw CocoaError(.fileNoSuchFile)
            }
        } catch {
            startupError = error.localizedDescription
            updateDockIcon()
            return false
        }
        // Resume: a state kept at the last quit is loaded once the machine
        // has started (not in previews or the self-test).
        let resumeFile = library.resumeFile(kind: kind)
        let resuming = atLaunch && windowsLaunch == nil && !isPreview && preferences.resume && resumeFile.exists
        if atLaunch && windowsLaunch == nil && !isPreview && !resuming {
            // (What a quit interrupted while saving, or a state not to use.)
            resumeFile.remove()
        }
        let boot = atLaunch ? windowsLaunch : nil
        var configuration = boot?.configuration ?? library.configuration(for: kind, rsBackend: preferences.rsBackend)
        // Copy the font grant only when first use actually copies a font path.
        if configuration.initialSettings.contains(where: { $0.key == "fontfile" && !$0.value.isEmpty }) {
            bookmarks.copyFile(name: Self.fontFileBookmark, from: .pc9821)
        }
        // Access to configured hard disks and mounted images must be in
        // place before the core opens them.
        let restored = bookmarks.restoreMounted()
        _ = bookmarks.restoreFile(name: Self.fontFileBookmark)
        // The shared folder, read-only until the settings are read (the
        // guest reaches it only once its driver has loaded, long after).
        _ = bookmarks.accessFolder(name: Self.sharedFolderBookmark, mode: .readOnly)
        // The SoundFont, one for both machine types: the core opens it as it
        // starts, before a state to resume is loaded (its access outlives a
        // switch of the machine type).
        if hasMIDI {
            await soundFonts.prepareForLaunch()
            configuration.soundFont = soundFonts.path
        }
        do {
            // Mount the boot floppy before the first frame. A resume must
            // also wait for the state before the BIOS can write to a disk.
            var audio = AudioOutput.Options(volume: Float(preferences.volume), isMuted: preferences.isMuted)
            if let windowsLaunch { audio.targetLatency = windowsLaunch.audioBuffer.seconds }
            try await session.start(configuration: configuration, kind: kind, audio: audio, paused: true)
            if let boot {
                guard let launchDisk else { throw RSWindows2000Launch.Failure.configuration }
                try await boot.attach(to: session, holding: launchDisk)
            }
        } catch {
            if boot != nil { await session.stop() }
            startupError = Self.describe(error)
            updateDockIcon()
            return false
        }
        if session.audioError != nil {
            post(Notice(title: String(localized: "Audio Unavailable"),
                        message: String(localized: "The emulator runs without sound."), isError: false,
                        symbol: "speaker.slash", isWarning: true))
        }
        var resumeOnlyFloppies: [Int] = []
        for (slot, url) in restored {
            switch slot {
            case .floppy(let drive) where preferences.remountFloppies || resuming:
                // (The state to resume has its floppies in; they need the
                // access the bookmarks give.)
                let protect = bookmarks.mountedBookmark(slot)?.isWriteProtected == true
                do {
                    try await session.insertFloppy(drive: drive, url: url, readOnly: protect || !BookmarkStore.isWritable(url))
                } catch {
                    if !resuming { post(floppyFailure(drive)) }
                }
                if !preferences.remountFloppies {
                    resumeOnlyFloppies.append(drive)
                }
            case .floppy(let drive):
                bookmarks.endAccess(for: .floppy(drive))
                bookmarks.setMounted(nil, slot: slot, kind: .floppy)
            case .cdrom:
                do {
                    try await session.setCD(url: url)
                } catch {
                    if !resuming { post(cdFailure) }
                }
            case .hardDisk:
                break
            }
        }
        await refreshDrives()
        await reloadSettings()
        await updateSharedFolderAccess()
        await reportSoundFontProblem()
        if resuming {
            guard await resume(from: resumeFile, resumeOnlyFloppies: resumeOnlyFloppies) else {
                await shutdown()
                return false
            }
        } else {
            recordReset()
        }
        try? await session.setSavesSettingsOnStop(!preferences.doNotSaveSettings)
        if boot?.fastStart == true { speedMode = .untilInput }
        session.resume()
        if !servicesStarted {
            servicesStarted = true
            gamepad.start()
            observeSystem()
            watchMessages()
        }
        updateActivity()
        updateDockIcon()
        return true
    }

    /// Loads the state kept at the last quit. The changes that waited for a
    /// reset then still wait; a state that cannot be used is dropped with a
    /// notice, and the machine starts afresh: without the floppies inserted
    /// only for the state (resumeOnlyFloppies) when they are not to be
    /// inserted again at launch.
    /// Returns false to quit before the first guest frame.
    private func resume(from file: ResumeFile, resumeOnlyFloppies: [Int]) async -> Bool {
        let outcome = await file.load(into: session)
        switch outcome {
        case .resumed(let tracker):
            await refreshDrives()
            await reloadSettings()
            resetCount += 1
            resetTracker = tracker
            updateDockIcon()
            post(Notice(title: String(localized: "Resumed"),
                        message: String(localized: "The machine continues where it stopped."), isError: false,
                        symbol: "play.circle"))
        case .fmgenRequired:
            // Running even the first frame could change a disk and make
            // the kept session impossible to resume with the other build.
            let alert = NSAlert()
            alert.alertStyle = .warning
            alert.messageText = String(localized: "Could Not Resume")
            alert.informativeText = String(localized: "This session needs fmgen. The fmgen edition uses a separate folder. Quit to keep the session files for recovery, or start afresh to discard them.")
            alert.addButton(withTitle: String(localized: "Keep and Quit"))
            alert.addButton(withTitle: String(localized: "Discard and Start Afresh")).hasDestructiveAction = true
            guard await runAlert(alert) == .alertSecondButtonReturn else { return false }
            file.remove()
            fallthrough
        case .discarded, .imagesChanged, .otherMachineType:
            if !resumeOnlyFloppies.isEmpty {
                for drive in resumeOnlyFloppies {
                    try? await session.ejectFloppy(drive: drive)
                    bookmarks.endAccess(for: .floppy(drive))
                    bookmarks.setMounted(nil, slot: .floppy(drive), kind: .floppy)
                }
                unopenedHardDisks = [:]
                try? await session.reset()
            }
            await refreshDrives()
            await reloadSettings()
            recordReset()
            if outcome == .otherMachineType {
                // (A file put there by hand: NP2A keeps each machine type's
                // in a file of its own.)
                post(Notice(title: String(localized: "Could Not Resume"),
                            message: String(localized: "The saved state belongs to \(machineType.other.displayName) mode, so the \(machineType.displayName) machine started afresh. The file was left as it is.",
                                            comment: "Status bar, after Could Not Resume. Arguments: the other machine type, the running one (PC-9821 or PC-9801)"),
                            isError: false, symbol: "exclamationmark.triangle", isWarning: true))
            } else if case .imagesChanged(let changes) = outcome, !changes.isEmpty {
                // Guarding the disks: an alert names the images, and the
                // status bar says it in short. (It comes before the alerts
                // of the core's messages, which wait for it.)
                let lines = changes.prefix(8).map(Self.describe) + (changes.count > 8 ? ["…"] : [])
                presentAlert(Notice(title: String(localized: "Could Not Resume"),
                                    message: Self.imagesChangedMessage(lines),
                                    isError: false, symbol: "exclamationmark.triangle", isWarning: true))
                post(Notice(title: String(localized: "Could Not Resume"), message: Self.imagesChangedStatusLine(changes),
                            isError: false, symbol: "exclamationmark.triangle", isWarning: true))
            } else if outcome != .fmgenRequired {
                post(Notice(title: String(localized: "Could Not Resume"),
                            message: String(localized: "The saved state could not be used. The machine started afresh."),
                            isError: false, symbol: "exclamationmark.triangle", isWarning: true))
            }
        case .none:
            recordReset()
        }
        return true
    }

    /// The alert's text when a resume found images changed: a line for each
    /// (describe(_:)), then what NP2A did about it.
    static func imagesChangedMessage(_ lines: [String]) -> String {
        lines.joined(separator: "\n") + "\n\n"
            + String(localized: "To protect the disks, NP2A discarded the saved state and started the machine afresh.",
                     comment: "After the lines that name the disk images that changed since the quit")
    }

    /// The status bar's line then (the alert names the images).
    static var imagesChangedStatusLine: String {
        String(localized: "The disk images differ from when NP2A saved the state. The machine started afresh.",
               comment: "Status bar, after Could Not Resume; an alert names the images")
    }

    /// The status bar's line when every image that changed is gone (a file
    /// deleted or moved away). What it says comes first: a narrow bar cuts
    /// the line at the end.
    static var imageMissingStatusLine: String {
        String(localized: "A disk image was not found, so the machine started afresh.",
               comment: "Status bar, after Could Not Resume when a disk image file is gone; an alert names it")
    }

    /// The status bar's line for changes: that an image is gone when every
    /// change is one, else that the images differ.
    static func imagesChangedStatusLine(_ changes: [ResumeFile.ImageChange]) -> String {
        guard !changes.isEmpty, changes.allSatisfy({ $0.kind == .missing }) else { return imagesChangedStatusLine }
        return imageMissingStatusLine
    }

    /// One image a resume found changed, by its drive and file name.
    static func describe(_ change: ResumeFile.ImageChange) -> String {
        let name = DriveNames.fileName(change.path)
        let drive: String = switch change.slot {
        case .floppy(let drive): DriveNames.floppy(drive, url: nil)
        case .hardDisk(let slot): DriveNames.slot(slot)
        case .cdrom: String(localized: "CD-ROM")
        case nil: String(localized: "a drive", comment: "Stands for a drive NP2A cannot name, in a resume notice")
        }
        return switch change.kind {
        case .missing:
            String(localized: "“\(name)” (\(drive)) is missing.",
                   comment: "Resume notice: a disk image file is gone. Arguments: file name, drive (FDD1, IDE #0, CD-ROM)")
        case .modified:
            String(localized: "“\(name)” (\(drive)) changed after NP2A saved the machine’s state.",
                   comment: "Resume notice: a disk image file was written or replaced since the quit. Arguments: file name, drive")
        case .removed:
            String(localized: "\(drive) no longer holds “\(name)”.",
                   comment: "Resume notice: the drive holds another image or none. Arguments: drive, file name")
        case .added:
            String(localized: "\(drive) holds “\(name)”, which it did not hold when NP2A saved the machine’s state.",
                   comment: "Resume notice: the drive holds an image it did not hold at the quit. Arguments: drive, file name")
        }
    }

    /// Saves settings and stops the core (np2a.ini is written on stop).
    func shutdown() async {
        soundFontDownload?.cancel()
        pasteTask?.cancel()
        messageTask?.cancel()
        noticeTask?.cancel()
        gamepad.stop()
        input.focusLost()
        if session.isRunning {
            if !isStartingAtLaunch { await commitSettings() }
            try? await session.setSavesSettingsOnStop(!isStartingAtLaunch && !preferences.doNotSaveSettings)
        }
        // Resume: the machine's state for the next launch, saved after any
        // reset under way. Previews and the self-test keep none.
        // (A machine that never started keeps the state it did not load.)
        if windowsLaunch == nil && !isPreview && !isStartingAtLaunch {
            if !preferences.resume {
                library.resumeFile(kind: machineType).remove()
            } else if session.isRunning {
                // Stops the machine; on failure nothing is kept, and the next
                // launch starts afresh.
                try? await library.resumeFile(kind: machineType).saveAndStop(session, tracker: resetTracker)
            }
        }
        await session.stop()
        launchDisk = nil
        bookmarks.endAllAccess()
        // The core freed the SoundFont as it stopped.
        soundFonts.endAccess()
        endActivity()
    }

    func applyPreferences() {
        renderer?.filter = preferences.filter
        renderer?.aspect = preferences.aspect
        input.keyboard.mapping = keyMapping
        input.mouseSpeed = preferences.mouseSpeed
        input.clickToCapture = preferences.clickToCapture
        input.seamlessMouse = preferences.seamlessMouse
        input.wheelAction = preferences.wheelAction
        input.modifiedWheelAction = preferences.modifiedWheelAction
        gamepad.mode = preferences.gamepadMode
        gamepad.mapping = preferences.gamepadButtons
        gamepad.usesDPad = preferences.gamepadDPad
        session.setAudioVolume(Float(preferences.volume))
        session.setAudioMuted(preferences.isMuted || (mutedInBackground && preferences.muteWhenInactive))
    }

    /// The toolbar and Settings edit the same preference. Apply it before
    /// the next mouse event, even when the Input pane is closed.
    var clickToCapture: Bool {
        get { preferences.clickToCapture }
        set {
            preferences.clickToCapture = newValue
            input.clickToCapture = newValue
        }
    }

    /// Temporarily choosing click capture in the toolbar preserves the
    /// user's choice for the next time capture is off.
    var seamlessMouse: Bool {
        get { preferences.seamlessMouse }
        set {
            if newValue {
                clickToCapture = false
                input.setMouseCaptured(false)
            }
            preferences.seamlessMouse = newValue
            input.seamlessMouse = newValue
        }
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
        case .none, .seamlessWheel, .cursorKeys, .rollKeys:
            return
        }
        applyPreferences()
    }

    // MARK: Machine settings

    /// Changes that wait for the next reset: settings that take effect at
    /// a reset and hard disk images that differ from what the machine was
    /// reset with (undoing a change clears it).
    var pendingResetChanges: [String] {
        guard settingsEditor.isLoaded, settingsEditor.kind == machineType else { return [] }
        // Imports may update a stored but unused key. A reset cannot
        // apply it. Disk slot names are not setting keys and still count.
        return resetTracker.pending(settings: settingsEditor.applied.values, images: imagesBySlotName)
            .filter { catalog.availability(of: $0) != .unused }
    }

    var resetPending: Bool { !pendingResetChanges.isEmpty }

    private var imagesBySlotName: [String: String] {
        Dictionary(uniqueKeysWithValues: hardDisks.map { ("\($0.key)", $0.value) })
    }

    /// The machine started or was reset with the settings and images it
    /// has now.
    private func recordReset() {
        midiConnectionStart = nil
        bookmarks.endStateDiskAccess()
        resetCount += 1
        guard settingsEditor.isLoaded else { return }
        resetTracker.machineWasReset(settings: settingsEditor.applied.values, images: imagesBySlotName)
        // The machine runs without the images the core could not open (its
        // message comes before or after this) and those NP2A cannot read.
        for (slot, path) in unopenedHardDisks {
            resetTracker.imageNotOpened(slot: slot, path: path)
        }
        for slot in hardDiskProblems.keys {
            if let path = hardDisks[slot] {
                resetTracker.imageNotOpened(slot: "\(slot)", path: path)
            }
        }
        // 1.44 MB floppy support, as the machine was reset with it, picks
        // the PC-9801 machine's icon.
        updateDockIcon()
    }

    /// The core could not open the image at path in slot: the machine runs
    /// without it.
    private func hardDiskNotOpened(_ slot: DiskSlot, path: String) {
        unopenedHardDisks["\(slot)"] = path
        resetTracker.imageNotOpened(slot: "\(slot)", path: path)
    }

    /// Whether a change of slot's image waits for a reset.
    func isHardDiskChangePending(_ slot: DiskSlot) -> Bool {
        pendingResetChanges.contains("\(slot)")
    }

    /// Reads the machine settings from the core into the shared editor.
    func reloadSettings() async {
        await settingsEditor.load(session)
    }

    /// A download may finish while a different control has a pending edit.
    /// Reflect only the value the synth changed, after any in-flight commit.
    func updateSoundFontSetting() async {
        while let writer = settingsWriter { _ = await writer.value }
        settingsEditor.didSetSoundFont(soundFonts.path)
    }

    /// Writes the edited machine settings; a reset is pending only if one
    /// of them takes effect at a reset (the others apply at once). With Do
    /// Not Save Settings, np2a.ini is not written.
    @discardableResult
    func commitSettings() async -> Bool {
        // Several changes can arrive while the core is writing the first
        // one. Compare each subsequent edit with what was actually written,
        // even when the user immediately returns to the old value.
        if let settingsWriter { return await settingsWriter.value }
        guard settingsEditor.isLoaded, session.isRunning, settingsEditor.settings != settingsEditor.applied else {
            return true
        }
        let writer = Task {
            defer { settingsWriter = nil }
            return await writeSettings()
        }
        settingsWriter = writer
        return await writer.value
    }

    private func writeSettings() async -> Bool {
        do {
            repeat {
                let before = settingsEditor.applied.values
                let keys = try await settingsEditor.commit(to: session, save: !preferences.doNotSaveSettings)
                guard !keys.isEmpty else { break }
                resetTracker.wrote(keys, before: before)
                if keys.contains(where: Self.sharedFolderKeys.contains) {
                    await updateSharedFolderAccess()
                }
                if keys.contains(where: DiskSlot.ideTypeKeys.contains) {
                    await refreshDrives()
                }
            } while settingsEditor.settings != settingsEditor.applied
            return true
        } catch {
            show(error)
            await reloadSettings()
            await updateSharedFolderAccess()
            return false
        }
    }

    /// A sheet opened for an earlier configuration must not edit the current one.
    func applyWindows2000(_ profile: RSWindows2000, selection: RSWindows2000.Selection) {
        guard !isSwitchingRSBackend, settingsEditor.isLoaded, settingsEditor.settings == profile.original else { return }
        let next = profile.configuration(selection)
        windows2000Changes.formUnion(next.changes(from: profile.original).map(\.key))
        settingsEditor.settings = next
        if selection.restoreDefaults {
            Task { await selectRSBackend(AppPreferences.defaults.rsBackend) }
        }
    }

    /// Both the picker and Restore Defaults change execution immediately.
    /// Save only an accepted choice, and only for the same machine.
    func selectRSBackend(_ mode: RSBackend) async {
        guard !isSwitchingRSBackend, preferences.rsBackend != mode, session.kind == .pc9821,
              settingsEditor.isLoaded, settingsEditor.catalog.hasFeature(.rs) else { return }
        isSwitchingRSBackend = true
        defer { isSwitchingRSBackend = false }
        do {
            try await session.selectRSBackend(mode)
            if session.kind == .pc9821 && settingsEditor.isLoaded { preferences.rsBackend = mode }
        } catch {
            if session.isRunning && session.kind == .pc9821 { show(error) }
        }
    }

    /// Changes a machine setting from a menu, through the shared editor.
    func setMachineSetting(_ change: (inout MachineSettings) -> Void) {
        change(&settingsEditor.settings)
        Task { await commitSettings() }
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

    func showROMFolder() {
        do {
            try library.prepare()
            NSWorkspace.shared.activateFileViewerSelecting([library.romsDirectory])
        } catch {
            show(error)
        }
    }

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
            settingsEditor.settings[bool: "FONT_ROM"] = true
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

    // MARK: Settings files

    /// File > Export Settings…: the machine settings as np2a.ini holds them.
    func exportSettings() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = String(localized: "NP2A Settings.ini")
        panel.allowedContentTypes = [Self.iniType]
        panel.message = String(localized: "Export the machine settings as an np2a.ini file.")
        present(panel) { [weak self] urls in
            guard let self, let url = urls.first else { return }
            Task {
                do {
                    let kind = self.machineType
                    let keys = SettingsFile.exportedKeys(for: kind)
                    let values = try await self.session.settings(keys)
                    let entries = keys.compactMap { key in values[key].map { SettingsFile.Entry(key, $0) } }
                    try Data(SettingsFile.export(entries, for: kind).utf8).write(to: url)
                    self.post(Notice(title: String(localized: "Settings Exported"), message: url.lastPathComponent,
                                     isError: false, symbol: "square.and.arrow.up"))
                } catch {
                    self.show(error)
                }
            }
        }
    }

    /// File > Import Settings…: an np2a.ini file, or an ini file of NP2kai
    /// for Windows.
    func importSettings() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [Self.iniType] + (UTType(filenameExtension: "npcfg").map { [$0] } ?? [])
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.message = String(localized: "Choose an np2a.ini file, or an ini file of NP2kai for Windows.")
        present(panel) { [weak self] urls in
            guard let self, let url = urls.first else { return }
            Task { await self.importSettings(from: url) }
        }
    }

    private static let iniType = UTType(filenameExtension: "ini") ?? .plainText

    /// Sets the settings a file holds, each checked by the core, and says
    /// what it did. Paths are set only when the person agrees; the shared
    /// folder's settings never (SettingsFile).
    func importSettings(from url: URL) async {
        guard session.isRunning else { return }
        let data: Data
        do {
            data = try Data(contentsOf: url)
        } catch {
            show(error)
            return
        }
        guard let text = SettingsFile.decode(data) else {
            show(String(localized: "Not a Settings File"),
                 String(localized: "“\(url.lastPathComponent)” holds no settings of NP2A or NP2kai."))
            return
        }
        // A file of the other machine type only (an export of it, or a
        // Windows np2.ini of NP2kai's other build): the import offers to
        // switch first, in one question.
        let types = SettingsFile.machineTypes(in: text)
        if !types.contains(machineType), let other = types.first {
            // What the file is, and in one sentence what switching does.
            let alert = NSAlert()
            alert.messageText = String(localized: "These are settings for \(other.displayName) mode.",
                                       comment: "Import question. Argument: PC-9821 or PC-9801")
            alert.informativeText = joinedSentences([
                String(localized: "“\(url.lastPathComponent)” holds no settings for \(machineType.displayName) mode.",
                       comment: "Import question. Arguments: file name, the running mode (PC-9821 or PC-9801)"),
                switchStopsSentence,
            ])
            alert.addButton(withTitle: String(localized: "Switch to \(other.displayName) Mode and Import",
                                              comment: "Button. Argument: PC-9821 or PC-9801"))
            alert.addButton(withTitle: String(localized: "Cancel"))
            guard await runAlert(alert) == .alertFirstButtonReturn, await switchMachineType(to: other) else { return }
        }
        guard let entries = SettingsFile.entries(in: text, for: machineType) else {
            show(String(localized: "Not a Settings File"),
                 String(localized: "“\(url.lastPathComponent)” holds no settings of NP2A or NP2kai."))
            return
        }
        let current: [String: String]
        do {
            current = try await session.settings(EmulatorCore.settingKeys(kind: machineType))
        } catch {
            show(error)
            return
        }
        let plan = SettingsFile.plan(entries, current: current, for: machineType)
        var toSet = plan.settings
        var skippedPaths: [String] = []
        if !plan.paths.isEmpty {
            let alert = NSAlert()
            alert.messageText = String(localized: "Import the paths in this file too?")
            let list = plan.paths.map { "\($0.key) = \($0.value)" }.joined(separator: "\n")
            alert.informativeText = String(localized: "The file names files and folders of the computer it was written on:\n\n\(list)\n\nNP2A can open a file only after you choose it in NP2A.")
            alert.addButton(withTitle: String(localized: "Skip Paths"))
            alert.addButton(withTitle: String(localized: "Import Paths"))
            alert.addButton(withTitle: String(localized: "Cancel"))
            switch await runAlert(alert) {
            case .alertFirstButtonReturn: skippedPaths = plan.paths.map(\.key)
            case .alertSecondButtonReturn: toSet += plan.paths
            default: return
            }
        }
        let before = settingsEditor.applied.values
        let hadSoundFont = soundFonts.isChosen
        let outcome = await SettingsFile.apply(toSet, to: session)
        if !outcome.applied.isEmpty && !preferences.doNotSaveSettings {
            try? await session.saveSettings()
        }
        await reloadSettings()
        resetTracker.wrote(outcome.applied, before: before)
        await refreshDrives()
        if outcome.applied.contains("sf2_file"), let path = try? await session.setting("sf2_file") {
            // An imported SoundFont path is the SoundFont of both machine
            // types, without access until the user chooses the file.
            soundFontDownload?.cancel()
            soundFonts.remember(path: path)
            let status = await reportSoundFontProblem()
            trackMIDIConnection(wasChosen: hadSoundFont, status: status)
        }
        // The Windows keys NP2A keeps as preferences.
        var rejected = outcome.rejected
        var changed = outcome.applied.count
        for entry in plan.preferences {
            switch SettingsFile.preference(entry) {
            case .gamepadButtons(let mapping): preferences.gamepadButtons = mapping
            case .gamepadDPad(let on): preferences.gamepadDPad = on
            case .resume(let on): preferences.resume = on
            case nil:
                rejected.append(entry)
                continue
            }
            changed += 1
        }
        if !plan.preferences.isEmpty {
            applyPreferences()
        }

        var lines = [changed == 0 ? String(localized: "No settings were changed.")
                                  : String(localized: "Settings changed: \(changed)")]
        if !rejected.isEmpty {
            let list = rejected.map { "\($0.key)=\($0.value)" }.joined(separator: ", ")
            lines.append(String(localized: "Values NP2A does not take, left as they were: \(list)"))
        }
        if !skippedPaths.isEmpty {
            lines.append(String(localized: "Paths not imported: \(skippedPaths.joined(separator: ", "))"))
        }
        if !plan.sharedFolder.isEmpty {
            lines.append(String(localized: "The shared folder is never imported; choose it in Settings > Devices."))
        }
        if !plan.unknown.isEmpty {
            lines.append(String(localized: "Keys skipped (NP2A does not have or does not import them): \(plan.unknown.count)"))
        }
        if resetPending {
            lines.append(String(localized: "Some changes take effect when the machine is reset."))
        }
        if outcome.applied.contains("sf2_file"), let hint = midiRecognitionHint { lines.append(hint) }
        presentAlert(Notice(title: String(localized: "Settings Imported"), message: lines.joined(separator: "\n"),
                            isError: !rejected.isEmpty))
    }

    /// Asks a question: the alert as a sheet on window, the window the
    /// person acted in (by default the main window), when it can; else as a
    /// window of its own. No other alert comes up meanwhile.
    private func runAlert(_ alert: NSAlert, on window: NSWindow? = nil) async -> NSApplication.ModalResponse {
        alertBlockers += 1
        defer { alertBlockers -= 1 }
        let host = window ?? mainWindow
        if let answerQuestion {
            return answerQuestion(alert, host)
        }
        if let host, host.isVisible, !host.isMiniaturized, host.attachedSheet == nil {
            return await alert.beginSheetModal(for: host)
        }
        return alert.runModal()
    }

    // MARK: Shared folder

    static let sharedFolderBookmark = "sharedFolder"
    static let sharedFolderKeys = SettingsFile.sharedFolderKeys

    /// Chooses the folder the guest's Hostdrv driver shares (hdrvroot) and
    /// keeps access to it across launches. From the Settings window: the
    /// panel is a sheet on it (window).
    func chooseSharedFolder(from window: NSWindow?) {
        let panel = NSOpenPanel()
        panel.message = String(localized: "Choose a folder to share with the PC-98.")
        panel.prompt = String(localized: "Share")
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.allowsMultipleSelection = false
        present(panel, on: window) { [weak self] urls in
            guard let self, let url = urls.first else { return }
            bookmarks.setFolder(url, name: Self.sharedFolderBookmark)
            sharedFolderAccess = nil
            settingsEditor.settings[text: "hdrvroot"] = url.path(percentEncoded: false)
            // Also when hdrvroot names the folder already (chosen again).
            Task { await updateSharedFolderAccess() }
        }
    }

    /// Starts, changes or ends access to the shared folder to match the
    /// settings: read-write while the guest may write or delete in it
    /// (hdrv_acc), read-only while it may only read, none while sharing is
    /// off (use_hdrv) or hdrvroot names a folder NP2A has no bookmark of
    /// (one set in np2a.ini by hand). A bookmarked folder that is gone turns
    /// sharing off with a notice; one that moved is shared at its new path.
    func updateSharedFolderAccess() async {
        openSharedFolderBookmark()
        guard settingsEditor.catalog.has("usehdrvn") else { return }
        let settings = settingsEditor.settings
        let canRead = settings[bool: "usehdrvn"] && settings[number: "hdrv_acc"] == 1 &&
                      sharedFolderAccess == .readOnly
        let folder = canRead ? settings[text: "hdrvroot"] : nil
        do {
            let opened = try await session.setReadOnlyNTFolder(folder)
            if !opened, let folder, folder == settingsEditor.settings[text: "hdrvroot"] {
                sharedFolderAccess = nil
                post(Notice(title: String(localized: "Shared Folder Not Found"),
                            message: String(localized: "NP2A cannot open this folder. Choose it again."),
                            isError: true, symbol: "folder.badge.questionmark"))
            }
        } catch {
            if canRead { show(error) }
        }
    }

    private func openSharedFolderBookmark() {
        let name = Self.sharedFolderBookmark
        let settings = settingsEditor.settings
        let root = settings[text: "hdrvroot"]
        guard settingsEditor.isLoaded, settings[bool: "use_hdrv"], !root.isEmpty,
              let path = bookmarks.folderPath(name: name), Self.samePath(path, root) else {
            bookmarks.endFolderAccess(name: name)
            sharedFolderAccess = nil
            return
        }
        let mode: BookmarkStore.FolderAccess = settings[number: "hdrv_acc"] & 0x6 != 0 ? .readWrite : .readOnly
        guard let url = bookmarks.accessFolder(name: name, mode: mode) else {
            sharedFolderAccess = nil
            post(Notice(title: String(localized: "Shared Folder Not Found"),
                        message: String(localized: "Sharing is off. Choose the folder again in Settings > Devices."),
                        isError: true, symbol: "folder.badge.questionmark"))
            setMachineSetting { $0[bool: "use_hdrv"] = false }
            return
        }
        sharedFolderAccess = mode
        let found = url.path(percentEncoded: false)
        if !Self.samePath(found, root) {
            setMachineSetting { $0[text: "hdrvroot"] = found }
        }
    }

    /// Whether two folder paths name the same folder (a trailing slash
    /// aside).
    private static func samePath(_ a: String, _ b: String) -> Bool {
        func trimmed(_ path: String) -> String {
            path.count > 1 && path.hasSuffix("/") ? String(path.dropLast()) : path
        }
        return trimmed(a) == trimmed(b)
    }

    // MARK: Machine type

    /// Settings > Machine > Machine mode and Machine > Machine Mode: asks first while a
    /// machine runs (switchQuestion), as a sheet on window, the window the
    /// person chose in (the Settings window from there; by default the main
    /// window), then switches. A choice of the machine type NP2A has tries
    /// to start it again when it is not running (a failed start). Returns
    /// whether it switched: false when the person cancelled, or nothing was
    /// to be done (the controls then show machineType again).
    @discardableResult
    func chooseMachineType(_ kind: CoreKind, from window: NSWindow? = nil) async -> Bool {
        guard machineTypeControlsEnabled, !isAskingMachineType, kind != machineType || !session.isRunning else {
            return false
        }
        if session.isRunning {
            isAskingMachineType = true
            let alert = switchQuestion(to: kind)
            alert.addButton(withTitle: String(localized: "Switch to \(kind.displayName) Mode",
                                              comment: "Button of the mode switch question. Argument: PC-9821 or PC-9801"))
            alert.addButton(withTitle: String(localized: "Cancel"))
            let answer = await runAlert(alert, on: window)
            isAskingMachineType = false
            guard answer == .alertFirstButtonReturn else { return false }
        }
        return await switchMachineType(to: kind)
    }

    /// The question before a switch to kind, without its buttons: what the
    /// switch does to the running machine (switchConsequences(to:)).
    func switchQuestion(to kind: CoreKind) -> NSAlert {
        let alert = NSAlert()
        alert.messageText = String(localized: "Switch to \(kind.displayName) mode?",
                                   comment: "Title of the mode switch question. Argument: PC-9821 or PC-9801")
        alert.informativeText = switchConsequences(to: kind)
        return alert
    }

    /// What a switch to kind does to the running machine [D8], in
    /// paragraphs: it stops, losing what it has not written to its disks,
    /// and kind's machine starts with what is its own; with Resume on, the
    /// running machine's state is not kept either. Empty while no machine
    /// runs.
    func switchConsequences(to kind: CoreKind) -> String {
        guard session.isRunning else { return "" }
        let running = machineType.displayName
        var paragraphs = [String(localized: "The running \(running) stops. Anything not yet written to its disks is lost. \(kind.displayName) mode starts with its own settings, disks and saved states.",
                                 comment: "Mode switch question. Arguments: the running mode, the other one (PC-9821 or PC-9801)")]
        if preferences.doNotSaveSettings {
            paragraphs.append(String(localized: "Saving machine settings is off. Switching discards changes to this machine’s settings. Shared preferences are kept."))
        }
        if preferences.resume {
            paragraphs.append(String(localized: "The current state of the \(running) is not kept. The next time you use \(running) mode, it starts afresh.",
                                     comment: "Mode switch question, with Resume on. Both arguments: the running mode (PC-9821 or PC-9801)"))
        }
        return paragraphs.joined(separator: "\n\n")
    }

    /// In one short sentence what a switch does (the questions that offer
    /// one besides something else: Open Recent, Import Settings, Load
    /// State). Empty while no machine runs.
    var switchStopsSentence: String {
        guard session.isRunning else { return "" }
        return String(localized: "Switching stops the running \(machineType.displayName).",
                      comment: "In questions that offer a mode switch. Argument: the running mode (PC-9821 or PC-9801)")
    }

    /// Switches to the machine type kind without asking: stops the machine
    /// (np2a.ini is written as at a quit; no state is kept for Resume and no
    /// resume file is read or removed [D8]), then starts kind's machine with
    /// its own settings, images and state slots, without a relaunch. Works
    /// with no machine running too (after a failed start). A start that
    /// fails says so, with an offer to switch back. Returns whether kind's
    /// machine runs.
    @discardableResult
    func switchMachineType(to kind: CoreKind) async -> Bool {
        guard machineTypeControlsEnabled else { return false }
        isSwitchingMachineType = true
        defer { isSwitchingMachineType = false }
        let previous = machineType
        pasteTask?.cancel()
        input.focusLost()
        let panels = machinePanels
        machinePanels.removeAll()
        for panel in panels { panel.cancel(nil) }
        showNewDisk = false
        // SwiftUI may not have delivered its last onChange yet. Finish
        // that edit in the outgoing machine before replacing the editor.
        if session.isRunning {
            guard await commitSettings() else { return false }
            try? await session.setSavesSettingsOnStop(!preferences.doNotSaveSettings)
        }
        settingsEditor.reset(kind: kind)
        if session.isRunning {
            await session.stop()
        }
        bookmarks.setMachine(kind)
        machineType = kind
        DriveNames.machineType = kind
        if preferences.machineMode != kind {
            preferences.machineMode = kind
        }
        hardDisks = [:]
        ideTypes = CoreCatalog(kind).appDefaults.ideTypes
        hardDiskProblems = [:]
        unopenedHardDisks = [:]
        hardDiskRemoved = false
        resetTracker = ResetTracker()
        sharedFolderAccess = nil
        autoPaused = false
        confirmReset = false
        confirmResetAfterAttach = false
        guard await startMachine(atLaunch: false) else {
            if previous != kind {
                presentStartFailure(offering: previous, switchingBack: true)
            }
            return false
        }
        post(Notice(title: String(localized: "\(kind.displayName) Mode", comment: "Notice after a switch of machine type. Argument: PC-9821 or PC-9801"),
                    message: String(localized: "The \(kind.displayName) machine started.",
                                    comment: "Notice after a switch of machine type. Argument: PC-9821 or PC-9801"),
                    isError: false, symbol: "arrow.triangle.2.circlepath"))
        return true
    }

    /// The alert when the machine of machineType did not start, with a
    /// button that switches to other (back to it after a switch).
    private func presentStartFailure(offering other: CoreKind, switchingBack: Bool) {
        var notice = Notice(title: String(localized: "Could Not Start the \(machineType.displayName)",
                                          comment: "Alert title. Argument: PC-9821 or PC-9801"),
                            message: startupError ?? "", isError: true)
        let title = switchingBack
            ? String(localized: "Switch Back to \(other.displayName) Mode", comment: "Button. Argument: PC-9821 or PC-9801")
            : String(localized: "Switch to \(other.displayName) Mode", comment: "Button of the mode switch question. Argument: PC-9821 or PC-9801")
        notice.actions.append(NoticeAction(title: title) { [weak self] in
            Task { await self?.switchMachineType(to: other) }
        })
        presentAlert(notice)
    }

    /// The Dock tile shows the machine type's icon (MachineIcon.icon(for:
    /// settingsAtReset:)): the bundle's for the PC-9821 machine. Previews
    /// leave it alone (the self-test checks it).
    func updateDockIcon() {
        guard !isPreview || SelfTest.isRequested else { return }
        DockIcon.shared.show(MachineIcon.icon(for: machineType, settingsAtReset: resetTracker.baseline))
    }

    // MARK: Recent images

    /// Opens a recent image (File > Open Recent, the drive menus, the
    /// toolbar): at once when it has been opened in the machine type NP2A
    /// runs (DiskBookmark.opening(in:)); else after a question that says
    /// which mode it was opened in and offers to switch to that mode and
    /// open it, to open it here (which records this mode for it too: it
    /// then opens in either without a question), or to cancel. An image
    /// this machine type cannot use at all (a CD-ROM image in PC-9801 mode)
    /// asks whatever it was opened in, and offers only the switch. A switch
    /// goes through the switch flow with this one question. open inserts
    /// the image into the machine then running.
    func openRecent(_ bookmark: DiskBookmark, open: @escaping @MainActor () -> Void) {
        guard case .asks(let target, let canOpenHere) = bookmark.opening(in: machineType) else {
            open()
            return
        }
        Task {
            let texts = Self.recentQuestion(name: bookmark.name, target: target, current: machineType,
                                            canOpenHere: canOpenHere)
            let alert = NSAlert()
            alert.messageText = String(localized: texts.title)
            alert.informativeText = joinedSentences([String(localized: texts.message), switchStopsSentence])
            alert.addButton(withTitle: String(localized: texts.switchButton))
            if let openButton = texts.openButton {
                alert.addButton(withTitle: String(localized: openButton))
            }
            alert.addButton(withTitle: String(localized: "Cancel"))
            switch await runAlert(alert) {
            case .alertFirstButtonReturn:
                guard machineTypeControlsEnabled, await switchMachineType(to: target) else { return }
                open()
            case .alertSecondButtonReturn where canOpenHere:
                open()
            default:
                return
            }
        }
    }

    /// The question before opening a recent image that asks first, as
    /// resources (the self-test shows them in English and Japanese):
    /// switch to target and open, open here (none when the machine type
    /// that runs cannot use the image: canOpenHere), or cancel. The message
    /// is followed by switchStopsSentence.
    static func recentQuestion(name: String, target: CoreKind, current: CoreKind, canOpenHere: Bool)
        -> (title: LocalizedStringResource, message: LocalizedStringResource,
            switchButton: LocalizedStringResource, openButton: LocalizedStringResource?) {
        let switchButton = LocalizedStringResource("Switch to \(target.displayName) Mode and Open",
                                                   comment: "Open Recent question, button. Argument: PC-9821 or PC-9801")
        guard canOpenHere else {
            // A CD-ROM image in PC-9801 mode.
            return (LocalizedStringResource("“\(name)” is a CD-ROM image.",
                                            comment: "Open Recent question, an image the running mode cannot use. Argument: file name"),
                    LocalizedStringResource("\(current.displayName) mode has no CD-ROM drive.",
                                            comment: "Argument: the running mode (PC-9801)"),
                    switchButton, nil)
        }
        return (LocalizedStringResource("“\(name)” was opened in \(target.displayName) mode.",
                                        comment: "Open Recent question. Arguments: file name, the mode the image was opened in (PC-9821 or PC-9801)"),
                LocalizedStringResource("Switch to \(target.displayName) mode to open it there, or open it in \(current.displayName) mode as it is now.",
                                        comment: "Open Recent question. Arguments: the mode the image was opened in, the running mode"),
                switchButton,
                LocalizedStringResource("Open in \(current.displayName) Mode",
                                        comment: "Open Recent question, button: open in the running mode. Argument: PC-9821 or PC-9801"))
    }

    /// The mode offered by Open Recent, if opening requires a choice.
    func recentSubtitle(_ bookmark: DiskBookmark) -> String? {
        guard case .asks(let target, _) = bookmark.opening(in: machineType) else { return nil }
        return target.displayName
    }

    /// VoiceOver's name of a recent image in the menus: the file name, and
    /// for one that asks before it opens, the mode it names
    /// (recentSubtitle(_:)).
    func recentAccessibilityLabel(_ bookmark: DiskBookmark) -> String {
        guard let modes = recentSubtitle(bookmark) else { return bookmark.name }
        return String(localized: "\(bookmark.name), used in \(modes) mode",
                      comment: "VoiceOver name of a recent image of the other mode in Open Recent. Arguments: file name, PC-9821 or PC-9801")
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
            guard await commitSettings() else { return }
            do {
                unopenedHardDisks = [:]
                try await session.reset()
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

    /// Installed slots in menu order, excluding images already opening.
    var availableDiskSlots: [DiskSlot] {
        hardDiskMenuEntries.compactMap { entry in
            guard case .hardDisk(let slot) = entry, !openingImages.contains(.hardDisk(slot)) else { return nil }
            if case .ide(let i) = slot, machineType == .pc9821,
               !ideTypes.indices.contains(i) || ideTypes[i] != .hardDisk { return nil }
            return slot
        }
    }

    /// Reserve a different, installed drive for each image in a batch.
    /// A drop on a particular floppy drive may replace the disk there.
    func open(_ urls: [URL], firstDrive: Int? = nil) {
        var floppies = session.floppies.indices.filter {
            session.driveStatus.floppyInstalled($0) && session.floppies[$0].isEmpty
                && !openingImages.contains(.floppy($0)) && $0 != firstDrive
        }
        if let firstDrive, session.driveStatus.floppyInstalled(firstDrive),
           !openingImages.contains(.floppy(firstDrive)) {
            floppies.insert(firstDrive, at: 0)
        }
        let disks = urls.filter { DiskImageKind.detect($0) == .hardDisk }
        let slots = availableDiskSlots.filter { disks.count == 1 || hardDisks[$0] == nil }
        var assignments = DiskSlot.assign(disks, to: slots).makeIterator()
        var extra: [String] = []
        for url in urls {
            switch DiskImageKind.detect(url) {
            case .floppy:
                guard !floppies.isEmpty else { extra.append(url.lastPathComponent); continue }
                insertFloppy(url, drive: floppies.removeFirst())
            case .hardDisk:
                guard let slot = assignments.next() ?? nil else { extra.append(url.lastPathComponent); continue }
                attachHardDisk(url, slot: slot)
            case .cdrom:
                guard !openingImages.contains(.cdrom) else { extra.append(url.lastPathComponent); continue }
                insertCD(url)
            case nil:
                show(String(localized: "Unsupported File"),
                     String(localized: "“\(url.lastPathComponent)” is not a disk image NP2A can use."))
            }
        }
        if !extra.isEmpty {
            show(String(localized: "No Available Drive"),
                 String(localized: "These images were not opened. Choose a drive in the Drives menu to replace a disk.")
                    + "\n\n" + extra.joined(separator: "\n"))
        }
    }

    func insertFloppy(_ url: URL, drive: Int, readOnly: Bool = false) {
        let slot = MountSlot.floppy(drive)
        guard openingImages.insert(slot).inserted else { return }
        Task {
            defer { openingImages.remove(slot) }
            do {
                try await bookmarks.replaceMount(url, slot: slot, kind: .floppy, readOnly: readOnly) {
                    try await session.insertFloppy(drive: drive, url: url, readOnly: readOnly || !BookmarkStore.isWritable(url))
                }
            } catch {
                presentAlert(floppyFailure(drive))
            }
        }
    }

    func insertRecent(_ bookmark: DiskBookmark, drive: Int) {
        guard let url = bookmarks.open(bookmark) else {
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
                bookmarks.endAccess(for: .floppy(drive))
                bookmarks.setMounted(nil, slot: .floppy(drive), kind: .floppy)
            } catch {
                show(error)
            }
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
                try await session.insertFloppy(drive: drive, url: url, readOnly: protect)
                bookmarks.setWriteProtection(protect, drive: drive)
            } catch {
                show(error)
            }
        }
    }

    /// offerReset: false when the machine does not have the image (it
    /// could not open it), so that a reset changes nothing.
    func attachHardDisk(_ url: URL?, slot: DiskSlot, offerReset: Bool = true) {
        if let url, !slot.acceptsHardDisk(fileExtension: url.pathExtension) {
            show(String(localized: "Unsupported File"),
                 String(localized: "“\(url.lastPathComponent)” cannot be connected to \(DriveNames.slot(slot)). Open it with File > Open Disk Image to select a compatible drive."))
            return
        }
        guard openingImages.insert(.hardDisk(slot)).inserted else { return }
        // No alert comes between the change and the question to reset.
        alertBlockers += 1
        Task {
            defer {
                alertBlockers -= 1
                openingImages.remove(.hardDisk(slot))
            }
            do {
                try await bookmarks.replaceMount(url, slot: .hardDisk(slot), kind: .hardDisk) {
                    try await session.setHardDisk(slot, url: url)
                }
                if !preferences.doNotSaveSettings {
                    try await session.saveSettings()
                }
                hardDiskRemoved = url == nil
                await refreshDrives()
                // (After the slot's image has been read again, so that the
                // pending reset does not show for a moment.)
                resetTracker.imageChanged(slot: "\(slot)")
                // Only where a reset would change something: removing an
                // image the machine could not open changes nothing.
                confirmResetAfterAttach = offerReset && isHardDiskChangePending(slot)
            } catch {
                show(error)
            }
        }
    }

    /// Attaches a recent hard disk image to a slot.
    func attachRecentHardDisk(_ bookmark: DiskBookmark, slot: DiskSlot) {
        // (A slot of the other machine type, after a switch to open it: the
        // first slot of this one.)
        let slot = catalog.hardDiskSlots.contains(slot) ? slot : catalog.hardDiskSlots[0]
        guard let url = bookmarks.open(bookmark) else {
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
        // Read one snapshot from a single core. In particular, .ide(0)
        // in one machine must never be published as SASI #0 in the other.
        let catalog = catalog
        guard session.isRunning, session.kind == catalog.kind,
              let (disks, types) = try? await session.perform({ core in
            var disks: [DiskSlot: String] = [:]
            for slot in catalog.hardDiskSlots {
                disks[slot] = core.hardDiskPath(slot)
            }
            var settings: [String: String] = [:]
            for key in catalog.ideTypeKeys { settings[key] = core.setting(key) }
            return (disks, MachineSettings(values: settings, kind: core.kind).ideTypes)
        }), machineType == catalog.kind, settingsEditor.kind == catalog.kind else { return }
        if hardDisks != disks { hardDisks = disks }
        if ideTypes != types { ideTypes = types }
        var problems: [DiskSlot: HardDiskProblem] = [:]
        for (slot, path) in disks {
            problems[slot] = hardDiskProblem(slot, path: path)
        }
        if hardDiskProblems != problems { hardDiskProblems = problems }
    }

    /// Why NP2A cannot open the image at path in slot; nil when it can.
    /// The sandbox hides a file NP2A has no access to, so a file that is
    /// not there and one NP2A may not open look alike unless NP2A chose it
    /// there (the slot's bookmark keeps that path, also after the file
    /// moved or was deleted: BookmarkStore.restoreMounted) or can read its
    /// folder. Without either, it is a path from imported settings or
    /// np2a.ini, which NP2A was never given access to.
    func hardDiskProblem(_ slot: DiskSlot, path: String) -> HardDiskProblem? {
        let fileManager = FileManager.default
        guard !fileManager.isReadableFile(atPath: path) else { return nil }
        let folder = URL(fileURLWithPath: path).deletingLastPathComponent().path
        if bookmarks.mountedBookmark(.hardDisk(slot))?.path == path
            || (!fileManager.fileExists(atPath: path) && fileManager.isReadableFile(atPath: folder)) {
            return .notFound
        }
        return .noAccess
    }

    /// The Hard Disk menu, ordered as in NP2kai's Windows version
    /// (CoreCatalog.hardDiskMenuEntries): the IDE units (the CD-ROM drive in
    /// its unit's place; units set to none are left out unless they still
    /// have an image), or in PC-9801 mode both SASI units; then SCSI IDs
    /// 0-3.
    var hardDiskMenuEntries: [HardDiskMenuEntry] {
        catalog.hardDiskMenuEntries(ideTypes: ideTypes, cdDrive: session.cdDrive, attached: Set(hardDisks.keys),
                                    settingsAtReset: resetTracker.baseline)
    }

    /// The attached hard disk images, one line per slot ("IDE #0: name"),
    /// with a note on those NP2A cannot open.
    var hardDiskSummary: [String] {
        hardDiskMenuEntries.compactMap { entry in
            guard case .hardDisk(let slot) = entry, let path = hardDisks[slot] else { return nil }
            let line = DriveNames.slot(slot, path: path)
            return hardDiskProblems[slot] == nil ? line : String(localized: "\(line) (cannot be opened)")
        }
    }

    /// Title of the offer to reset after a hard disk change.
    var hardDiskResetTitle: String {
        hardDiskRemoved ? String(localized: "Reset to remove the hard disk?")
                        : String(localized: "Reset to use the new hard disk?")
    }

    func insertCD(_ url: URL?, track: URL? = nil) {
        guard session.cdDrive != nil else {
            show(String(localized: "No CD-ROM Drive"),
                 catalog.hasCDDrive
                    ? String(localized: "Set an IDE unit to CD-ROM in Settings > Drives, then reset the machine.")
                    : joinedSentences([
                        String(localized: "\(machineType.displayName) mode has no CD-ROM drive.",
                               comment: "Argument: the running mode (PC-9801)"),
                        String(localized: "Switch to \(CoreKind.pc9821.displayName) mode to use CD-ROM images.",
                               comment: "Argument: PC-9821"),
                    ]))
            return
        }
        guard openingImages.insert(.cdrom).inserted else { return }
        Task {
            defer { openingImages.remove(.cdrom) }
            do {
                try await bookmarks.replaceMount(url, slot: .cdrom, kind: .cdrom, cdTrack: track) {
                    try await session.setCD(url: url)
                }
            } catch {
                var notice = cdFailure
                if let url, ["cue", "ccd", "cdm", "mds"].contains(url.pathExtension.lowercased()) {
                    notice.actions.append(NoticeAction(title: String(localized: "Choose Track File…")) { [weak model = self] in
                        model?.chooseCDTrack(for: url)
                    })
                }
                presentAlert(notice)
            }
        }
    }

    /// Opening a CUE or other descriptor through Finder does not by
    /// itself grant the sandbox access to the file it references.
    private func chooseCDTrack(for image: URL) {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = false
        panel.directoryURL = image.deletingLastPathComponent()
        panel.message = String(localized: "Select the track file for “\(image.lastPathComponent)” (for example, the matching BIN, IMG or MDF). NP2A remembers read access to this file with the disc.")
        present(panel) { [weak self] urls in
            if let track = urls.first { self?.insertCD(image, track: track) }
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
    func present(_ panel: NSSavePanel, on window: NSWindow? = nil, shared: Bool = false,
                 done: @escaping @MainActor ([URL]) -> Void) {
        let urls = { (panel: NSSavePanel) -> [URL] in
            if let open = panel as? NSOpenPanel { return open.urls }
            return panel.url.map { [$0] } ?? []
        }
        if let host = window ?? mainWindow, host.isVisible, !host.isMiniaturized, host.attachedSheet == nil {
            if !shared { machinePanels.insert(panel) }
            panel.beginSheetModal(for: host) { [weak self] response in
                MainActor.assumeIsolated {
                    let current = shared || self?.machinePanels.remove(panel) != nil
                    done(current && response == .OK ? urls(panel) : [])
                }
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
        guard let url = bookmarks.open(bookmark) else {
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

    func chooseCD(from window: NSWindow? = nil) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.cdTypes
        panel.message = String(localized: "Choose a CD-ROM image.")
        present(panel, on: window) { [weak self] urls in
            if let url = urls.first { self?.insertCD(url) }
        }
    }

    /// window: the Settings window, when its Drives pane asks. path: the
    /// image NP2A could not open, which the panel shows to be chosen (which
    /// also gives NP2A access to it).
    func chooseHardDisk(slot: DiskSlot, from window: NSWindow? = nil, near path: String? = nil) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = Self.types(DiskImageKind.hardDiskExtensions.filter { slot.acceptsHardDisk(fileExtension: $0) })
        if let path {
            panel.directoryURL = BookmarkStore.panelFolder(for: path)
            panel.message = String(localized: "Choose “\(DriveNames.fileName(path))” so that NP2A can open it for \(DriveNames.slot(slot)).")
        } else {
            panel.message = String(localized: "Choose a hard disk image for \(DriveNames.slot(slot)).")
        }
        present(panel, on: window) { [weak self] urls in
            if let url = urls.first { self?.attachHardDisk(url, slot: slot) }
        }
    }

    // MARK: States

    func saveState(slot: Int) {
        let url = library.stateURL(slot: slot, kind: machineType)
        Task {
            do {
                try await bookmarks.saveSlot(from: session, to: url)
                post(Notice(title: String(localized: "State Saved"),
                            message: String(localized: "Saved to slot \(slot)."), isError: false,
                            symbol: "checkmark.circle"))
            } catch {
                show(error)
            }
        }
    }

    func loadState(slot: Int) {
        loadState(from: library.stateURL(slot: slot, kind: machineType), slot: slot)
    }

    /// Loads the state at url, and says so in the status bar as a save
    /// does. A state of the other machine type (a file put in the slot's
    /// place by hand: each machine type has slots of its own) is refused in
    /// its own words, with an offer to switch to that machine type and load
    /// this same file there.
    private func loadState(from url: URL, slot: Int) {
        Task {
            do {
                try await bookmarks.loadSlot(into: session, from: url)
                await refreshDrives()
                postStateLoaded(slot: slot)
            } catch let mismatch as MachineTypeMismatch {
                // One question: what the state is, and in one sentence what
                // the switch does.
                let other = mismatch.found
                let message = joinedSentences([
                    String(localized: "The state in slot \(slot) was saved in \(other.displayName) mode and cannot be loaded in \(mismatch.expected.displayName) mode.",
                           comment: "Alert. Arguments: slot number, the state's mode, the running mode (PC-9821 or PC-9801)"),
                    switchStopsSentence,
                ])
                var notice = Notice(title: String(localized: "Could Not Load the State"), message: message, isError: true)
                notice.actions.append(NoticeAction(title: String(localized: "Switch to \(other.displayName) Mode and Load",
                                                                 comment: "Button. Argument: PC-9821 or PC-9801")) { [self] in
                    switchAndLoadState(from: url, slot: slot, kind: other)
                })
                presentAlert(notice)
            } catch {
                show(error)
            }
        }
    }

    /// Switches to kind (the alert that offered it said what that does)
    /// and loads the state at url there: the same file, not kind's slot.
    private func switchAndLoadState(from url: URL, slot: Int, kind: CoreKind) {
        Task {
            guard await switchMachineType(to: kind) else { return }
            do {
                try await bookmarks.loadSlot(into: session, from: url)
                await refreshDrives()
                postStateLoaded(slot: slot)
            } catch {
                show(error)
            }
        }
    }

    /// The status bar's notice after a state was loaded.
    private func postStateLoaded(slot: Int) {
        midiConnectionStart = nil
        post(Notice(title: String(localized: "State Loaded"),
                    message: String(localized: "Loaded from slot \(slot)."), isError: false,
                    symbol: "checkmark.circle"))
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

    func showTextInstructions() {
        presentAlert(Notice(title: String(localized: "Start NPCLIP in Windows"),
                            message: String(localized: "Install the NT version of NPCLIP.INF in Windows 2000, restart Windows, then run NPCLIP.EXE. Choose the direction of each transfer in the Edit menu."),
                            isError: false))
    }

    // Read the pasteboard only for an explicit send. Guest writes land in
    // the private endpoint and cannot replace the Mac clipboard by themselves.
    func sendClipboardText(_ endpoint: RSTextTransfer) {
        guard isRunning, endpoint.ready, !endpoint.pending,
              let text = NSPasteboard.general.string(forType: .string), !text.isEmpty else {
            post(Notice(title: String(localized: "Copy some text on the Mac first"), message: "",
                        isError: false, isWarning: true))
            return
        }
        Task {
            guard (try? await session.sendText(text, to: endpoint)) == true else {
                post(Notice(title: String(localized: "Could Not Send Text"),
                            message: String(localized: "Check NPCLIP or try a shorter selection."),
                            isError: false, isWarning: true))
                return
            }
            post(Notice(title: String(localized: "Text Sent to Windows"), message: "",
                        isError: false, symbol: "doc.on.clipboard"))
        }
    }

    func receiveClipboardText(_ endpoint: RSTextTransfer) {
        let board = NSPasteboard.general
        let previous = board.changeCount
        Task {
            guard let text = try? await session.receiveText(from: endpoint), !text.isEmpty,
                  board.changeCount == previous else {
                post(Notice(title: String(localized: "Clipboard Changed"),
                            message: String(localized: "Copy the text in Windows again."),
                            isError: false, isWarning: true))
                return
            }
            board.prepareForNewContents(with: .currentHostOnly)
            if board.setString(text, forType: .string) {
                post(Notice(title: String(localized: "Text Copied from Windows"), message: "",
                            isError: false, symbol: "doc.on.clipboard"))
            } else {
                post(Notice(title: String(localized: "Could Not Copy Text"),
                            message: String(localized: "Copy the text in Windows again."),
                            isError: false, isWarning: true))
            }
        }
    }

    // MARK: Messages and errors

    private func floppyFailure(_ drive: Int) -> Notice {
        Notice(title: String(localized: "Could Not Open the Floppy Disk Image"),
               message: String(localized: "Check that the image for drive \(drive + 1) is readable and in a supported format."),
               isError: false, symbol: "exclamationmark.triangle", isWarning: true)
    }

    private var cdFailure: Notice {
        Notice(title: String(localized: "Could Not Open the CD-ROM Image"),
               message: String(localized: "Check that the image is readable and in a supported format. A disc with multiple files needs its track files too."),
               isError: false, symbol: "exclamationmark.triangle", isWarning: true)
    }

    private func watchMessages() {
        messageTask?.cancel()
        messageTask = Task { [weak self] in
            while !Task.isCancelled {
                guard let self else { return }
                // Stop observing the changing byte count after the first
                // MIDI message, including when Settings is closed.
                if let start = midiConnectionStart, session.midiBytes != start {
                    midiConnectionStart = nil
                }
                // One alert at a time: the next message waits until the
                // window is free and the alerts before it have shown.
                if queuedAlerts.isEmpty, isFreeForAlert, let message = session.takePendingMessage() {
                    if case .machineReset(_, explained: true) = CoreMessage(message) {
                        // The message before it said so.
                        continue
                    }
                    var path: String?
                    if case .floppyNotOpened(let drive) = CoreMessage(message),
                       (try? await session.perform({ $0.floppyState(drive: drive).isEmpty })) == true {
                        bookmarks.endAccess(for: .floppy(drive))
                        bookmarks.setMounted(nil, slot: .floppy(drive), kind: .floppy)
                    }
                    if case .cdNotOpened = CoreMessage(message),
                       (try? await session.perform({ $0.cdPath == nil })) == true {
                        bookmarks.endAccess(for: .cdrom)
                        bookmarks.setMounted(nil, slot: .cdrom, kind: .cdrom)
                    }
                    if case .hardDiskNotOpened(let slot, _) = CoreMessage(message) {
                        await refreshDrives()
                        path = hardDisks[slot]
                        if let path { hardDiskNotOpened(slot, path: path) }
                    }
                    let notice = notice(for: message, hardDiskPath: path)
                    if message.level == .info { post(notice) } else { presentAlert(notice) }
                }
                try? await Task.sleep(for: .milliseconds(200))
            }
        }
    }

    /// The notice for a message of the core, in NP2A's words (CoreMessage).
    /// hardDiskPath: the image of the slot a hard disk message is about; the
    /// notice names it and offers to choose it again or to remove it.
    func notice(for message: EmulatorMessage, hardDiskPath path: String? = nil) -> Notice {
        func notice(_ title: String, _ text: String, error: Bool = true) -> Notice {
            Notice(title: title, message: text, isError: error && message.level == .error,
                   symbol: "exclamationmark.triangle", isWarning: error)
        }
        switch CoreMessage(message) {
        case .floppyNotOpened(let drive):
            return floppyFailure(drive)
        case .cdNotOpened:
            return cdFailure
        case .hardDiskNotOpened(let slot, let inUse):
            let slotName = DriveNames.slot(slot)
            var lines: [String]
            if let path {
                let name = DriveNames.fileName(path)
                lines = [String(localized: "NP2A could not open “\(name)” in \(slotName). The machine started without it.")]
                if inUse {
                    lines.append(String(localized: "Another app has the file open. Quit that app, then reset the machine."))
                } else {
                    lines.append(hardDiskProblem(slot, path: path)?.help
                                 ?? String(localized: "The file may be damaged or not a hard disk image."))
                }
            } else {
                lines = [String(localized: "NP2A could not open the hard disk image in \(slotName). The machine started without it.")]
            }
            var result = Notice(title: String(localized: "Could Not Open the Hard Disk Image"),
                                message: lines.joined(separator: "\n\n"), isError: false,
                                symbol: "exclamationmark.triangle", isWarning: true)
            if let path, !inUse {
                result.actions.append(NoticeAction(title: String(localized: "Choose “\(DriveNames.fileName(path))”…")) {
                    [weak self] in self?.chooseHardDisk(slot: slot, near: path)
                })
            }
            if path != nil {
                result.actions.append(NoticeAction(title: String(localized: "Remove from \(slotName)")) {
                    [weak self] in self?.attachHardDisk(nil, slot: slot, offerReset: false)
                })
            }
            return result
        case .ideControllerFailed(let detail):
            return notice(String(localized: "IDE Controller Error"),
                          String(localized: "The emulated IDE controller received a command it does not know (\(detail)), and the machine was reset.",
                                 comment: "The argument is the core's text, such as “ideio: unknown command ff”"))
        case .machineReset(let detail, _):
            return notice(String(localized: "Machine Reset", comment: "Title of a notice: the core gave up and reset the machine"),
                          String(localized: "The emulator core stopped on an error it cannot handle, and the machine was reset (\(detail)).",
                                 comment: "The argument is where the core stopped, such as “exit(1) at ideio.c:390”"))
        case .extendedMemoryUnavailable:
            return notice(String(localized: "Not Enough Memory"),
                          String(localized: "NP2A could not reserve the extended memory, and the machine runs without it. Choose a smaller memory size in Settings > Machine."))
        case .cpuFailed(let detail):
            return notice(String(localized: "CPU Error"),
                          String(localized: "The emulated CPU stopped on an error, and the machine was reset.") + "\n\n" + detail)
        case .cpuWarning(let detail):
            return notice(String(localized: "CPU Warning"), detail)
        case .cpuOutput(let detail):
            return notice(String(localized: "CPU Message"), detail, error: false)
        case .guestQuit:
            return Notice(title: String(localized: "Quit Requested"),
                          message: String(localized: "The PC-98 asked the emulator to quit. Quit NP2A when you are done."),
                          isError: false, symbol: "power")
        case .stateNeedsFMGen:
            return notice(String(localized: "Could Not Load the State"),
                          String(localized: "The state was saved with fmgen, which this build does not include. The machine was reset."))
        case .stateNeedsSoundBlaster16:
            return notice(String(localized: "Could Not Load the State"),
                          String(localized: "The state was saved with a Sound Blaster 16 board, which this build does not include. The machine was reset."))
        case .other(let title, let text):
            return Notice(title: title.isEmpty ? String(localized: "NP2A-RS") : title, message: text,
                          isError: message.level == .error)
        }
    }

    /// Shows a notice for noticeDuration (warningDuration for a failure)
    /// and has VoiceOver read it.
    func post(_ notice: Notice) {
        self.notice = notice
        AccessibilityNotification.Announcement(notice.summary).post()
        noticeTask?.cancel()
        noticeTask = Task { [weak self] in
            try? await Task.sleep(for: notice.isFailure ? Self.warningDuration : Self.noticeDuration)
            guard !Task.isCancelled, let self, self.notice?.id == notice.id else { return }
            self.notice = nil
        }
    }

    func show(_ title: String, _ message: String) {
        presentAlert(Notice(title: title, message: message, isError: true))
    }

    /// Shows notice as the alert: at once when the window is free, else
    /// after the alerts before it, each once the window is free, so that
    /// two never overlap.
    func presentAlert(_ notice: Notice) {
        if queuedAlerts.isEmpty, isFreeForAlert {
            alert = notice
        } else {
            queuedAlerts.append(notice)
            showQueuedAlerts()
        }
    }

    /// Whether an alert may come up now: none is up, the main window shows
    /// no sheet (an alert on its way out, an open panel, a question), no
    /// question to reset is up and nothing an alert's button started is
    /// still at work.
    private var isFreeForAlert: Bool {
        alert == nil && alertBlockers == 0 && !confirmReset && !confirmResetAfterAttach
            && mainWindow?.attachedSheet == nil
    }

    /// Shows the queued alerts in turn, each once the window is free (for
    /// as long as that takes: an open panel can stay up for minutes).
    private func showQueuedAlerts() {
        guard alertQueueTask == nil else { return }
        alertQueueTask = Task { [weak self] in
            while let self, !queuedAlerts.isEmpty {
                if isFreeForAlert {
                    alert = queuedAlerts.removeFirst()
                }
                try? await Task.sleep(for: .milliseconds(50))
            }
            self?.alertQueueTask = nil
        }
    }

    /// Runs an alert's button once the alert has gone: a panel it opens is
    /// then a sheet on the main window, not a window of its own beside the
    /// alert. Until the button's work is done (a panel run as a window of
    /// its own included), no other alert comes up.
    func perform(_ action: NoticeAction) {
        alertBlockers += 1
        afterSheet { [weak self] in
            action.perform()
            self?.alertBlockers -= 1
        }
    }

    /// Runs body once the main window shows no sheet (an alert on its way
    /// out), or after two seconds at most.
    private func afterSheet(_ body: @escaping @MainActor @Sendable () -> Void) {
        Task { [weak self] in
            for _ in 0..<100 {
                guard let window = self?.mainWindow, window.attachedSheet != nil else { break }
                try? await Task.sleep(for: .milliseconds(20))
            }
            body()
        }
    }

    func show(_ error: any Error) {
        show(String(localized: "The operation could not be completed."), Self.describe(error))
    }

    static func describe(_ error: any Error) -> String {
        switch error {
        case is RSSharedFolderBusy:
            String(localized: "Close files on the Windows shared drive before saving.")
        case let error as EmulatorError:
            switch error {
            case .invalidArgument: String(localized: "The emulator rejected the request (invalid argument).")
            case .invalidState: String(localized: "The emulator is not ready for this request.")
            case .io: String(localized: "The file could not be read or written.")
            case .fmgenRequired: String(localized: "To load this state, open it with a build of NP2A that includes fmgen.")
            case .failed: String(localized: "The emulator reported an error.")
            }
        case let error as EmulatorSessionError:
            switch error {
            case .notRunning: String(localized: "The emulator is not running.")
            case .alreadyRunning: String(localized: "The emulator is already running.")
            case .cancelled: String(localized: "The emulator stopped before the request ran.")
            }
        case let error as MachineTypeMismatch:
            String(localized: "The file belongs to \(error.found.displayName) mode, and the \(error.expected.displayName) machine cannot use it.",
                   comment: "Error. Arguments: the file's machine type, the running one (PC-9821 or PC-9801)")
        case let error as StateImageUnavailable:
            String(localized: "The state needs a disk image at “\(error.path)”. Restore the image at its original location and try again.")
        default:
            error.localizedDescription
        }
    }

    // MARK: Title

    var windowTitle: String {
        if let name = session.floppies.first(where: { !$0.isEmpty })?.url?.deletingPathExtension().lastPathComponent {
            return "NP2A-RS — \(name)"
        }
        let title = "NP2A-RS"
        if let windowsLaunch { return "\(title) — \(windowsLaunch.image.deletingPathExtension().lastPathComponent)" }
        return title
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
        if session.speedMode == .untilInput { return String(localized: "Fast forward until a key or click") }
        if session.speedMode == .noWait { return String(localized: "No Wait") }
        if resetPending { return String(localized: "Changes take effect when the machine is reset.") }
        // Else the machine type, which the status bar shows at its end.
        return machineType.displayName
    }

    // MARK: Status bar

    /// The status bar's message: the notice; else the mouse capture hint,
    /// Paused, No Wait or a pending reset; else none.
    var statusMessage: StatusMessage? {
        if let notice {
            return StatusMessage(id: notice.id.uuidString, symbol: notice.symbol, title: notice.title,
                                 detail: notice.message.isEmpty ? nil : Notice.singleLine(notice.message),
                                 isProminent: true, isWarning: notice.isFailure)
        }
        if input.isMouseCaptured {
            return StatusMessage(id: "mouseCaptured", symbol: "cursorarrow.rays",
                                 title: String(localized: "Mouse captured. Press ⇧⌘M to release."),
                                 shortTitle: String(localized: "⇧⌘M releases the mouse"), isProminent: true)
        }
        if isPaused {
            return StatusMessage(id: "paused", symbol: "pause.circle", title: String(localized: "Paused"))
        }
        if session.speedMode == .untilInput {
            return StatusMessage(id: "untilInput", symbol: "forward.fill",
                                 title: String(localized: "Fast forward until a key or click"))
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

#if DEBUG
extension AppModel {
    /// For previews, which start no machine: a configured hard disk image
    /// and what NP2A makes of it.
    func setHardDiskForPreview(_ path: String, slot: DiskSlot, problem: HardDiskProblem?) {
        hardDisks[slot] = path
        hardDiskProblems[slot] = problem
    }
}
#endif
