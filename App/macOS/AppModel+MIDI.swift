//
// AppModel+MIDI.swift: the SoundFont the MIDI boards play through, and
// what the app says about it.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import Observation
import UniformTypeIdentifiers

/// What the app shows of the MIDI output (Settings > Devices, the status
/// bar): the session's summary with the chosen file.
struct MIDIDisplay: Equatable {
    enum State: Equatable {
        /// No SoundFont is chosen: MIDI is silent.
        case none
        case loaded
        /// The SoundFont cannot be used, or a port is not mixed.
        case problem
    }

    var state: State
    /// The SoundFont's own title (loaded).
    var title: String
    /// The chosen file's name.
    var fileName: String?
    /// The chosen file's size in bytes, when known.
    var fileSize: UInt64?
    /// Why MIDI does not sound (problem).
    var problem: String?
    /// A MIDI board was on at the last reset or state load.
    var hasBoard: Bool

    init(summary: MIDISummary, fileName: String?, fileSize: UInt64?) {
        self.fileName = fileName
        self.fileSize = fileSize
        title = summary.name
        hasBoard = !summary.boards.isEmpty
        problem = Self.problem(summary.soundFont, summary.problem)
            ?? (summary.dropped.isEmpty ? nil
                : String(localized: "The MIDI synthesizer cannot be mixed with this combination of sound boards."))
        switch summary.soundFont {
        case .none: state = .none
        case .loaded: state = problem == nil ? .loaded : .problem
        case .notFound, .noAccess, .unusable: state = .problem
        }
    }

    /// The text for a SoundFont that cannot be used, or a synthesizer that
    /// failed; nil when there is nothing wrong.
    static func problem(_ state: MIDIStatus.SoundFontState, _ problem: MIDIStatus.Problem) -> String? {
        switch state {
        case .none:
            return nil
        case .notFound:
            return String(localized: "The SoundFont file was moved or deleted. Choose it again where it is now.")
        case .noAccess:
            return String(localized: "NP2A has no access to the SoundFont file. Choose it once in Settings > Devices.")
        case .unusable, .loaded:
            switch problem {
            case .none:
                return state == .unusable ? String(localized: "The file is not a SoundFont NP2A can use.") : nil
            case .notSoundFont:
                return String(localized: "The file is not a SoundFont.")
            case .unsupported:
                return String(localized: "NP2A cannot use this kind of SoundFont. Choose an uncompressed SoundFont 2 (.sf2) file.")
            case .damaged:
                return String(localized: "The SoundFont file is damaged or has no instruments.")
            case .readFailed:
                return String(localized: "The SoundFont file could not be read.")
            case .outOfMemory:
                return String(localized: "There is not enough memory for the SoundFont.")
            case .synthesizer, .internal:
                return String(localized: "The MIDI synthesizer could not start.")
            }
        }
    }
}

extension AppModel {
    /// The MIDI output as the app shows it.
    var midiDisplay: MIDIDisplay {
        #if DEBUG
        if let midiDisplayForPreview { return midiDisplayForPreview }
        #endif
        return MIDIDisplay(summary: session.midi, fileName: soundFonts.fileName, fileSize: soundFonts.fileSize)
    }

    /// Whether this build plays MIDI (NP2A_MIDI).
    var hasMIDI: Bool { catalog.hasFeature(.midi) }

    /// A board or its switches wait for reset. Neither the SoundFont nor
    /// the module selection belongs to this group.
    var midiBoardResetPending: Bool {
        pendingResetChanges.contains(where: SettingsPane.midiBoardKeys.contains)
    }

    /// Without a chosen bank the board does not answer the guest. We
    /// cannot know whether the program already probed it and gave up.
    func trackMIDIConnection(wasChosen: Bool, status: MIDIStatus?) {
        guard !wasChosen, let status, status.soundFont == .loaded, status.problem == .none,
              !status.synths.isEmpty, status.dropped.isEmpty else {
            midiConnectionStart = nil
            return
        }
        midiConnectionStart = status.bytes
    }

    /// Optional recovery advice is separate from actual pending settings.
    var midiRecognitionHint: String? {
        guard let start = midiConnectionStart, session.isRunning, session.midiBytes == start,
              session.midi.soundFont == .loaded, !session.midi.ports.isEmpty, !midiBoardResetPending else { return nil }
        return String(localized: "If the game cannot find the MIDI board, restart the game. If that doesn’t help, save your work and choose Machine > Reset…")
    }

    /// Settings > Devices: chooses the SoundFont, for both machine types.
    /// The panel is a sheet on window (the Settings window).
    func chooseSoundFont(from window: NSWindow?) {
        let panel = NSOpenPanel()
        panel.message = String(localized: "Choose a SoundFont 2 (.sf2) file.")
        panel.allowedContentTypes = [UTType(filenameExtension: "sf2") ?? .data]
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        if !soundFonts.customPath.isEmpty {
            panel.directoryURL = BookmarkStore.panelFolder(for: soundFonts.customPath)
        }
        present(panel, on: window, shared: true) { [weak self] urls in
            guard let self, let url = urls.first else { return }
            Task { await self.setSoundFont(url) }
        }
    }

    /// The download belongs to the app so closing Settings or changing tabs
    /// leaves it running. Only the explicit Download button starts a request.
    func downloadStandardSoundFont() {
        guard hasMIDI, session.isRunning, soundFontDownload == nil, !isChangingSoundFont else { return }
        soundFontProblem = nil
        soundFontProgress = .downloading(.soba, received: 0, total: StandardSoundFont.Mirror.soba.bytes)
        soundFontDownload = Task {
            defer {
                soundFontProgress = nil
                soundFontDownload = nil
            }
            do {
                try await soundFonts.standard.install { [self] progress in
                    Task { @MainActor in
                        guard self.soundFontDownload != nil else { return }
                        self.soundFontProgress = progress
                    }
                }
                // A download can outlive the machine that started it. Wait
                // for the new core before applying the bank between frames.
                if isSwitchingMachineType {
                    for await switching in Observations({ self.isSwitchingMachineType }) {
                        if !switching { break }
                    }
                }
                try Task.checkCancellation()
                if session.isRunning {
                    await selectSoundFont(.standard)
                } else {
                    await soundFonts.prepareForLaunch()
                }
            } catch {
                guard !Task.isCancelled else { return }
                let message: String
                switch error {
                case StandardSoundFont.Failure.invalidFile:
                    message = String(localized: "The SoundFont did not match the expected file. Try downloading it again.")
                case StandardSoundFont.Failure.missingNotice:
                    message = String(localized: "The FluidR3 license is missing. Reinstall NP2A.")
                case StandardSoundFont.Failure.unavailable:
                    message = String(localized: "The SoundFont download failed. Check your connection and try again.")
                default:
                    message = error.localizedDescription
                }
                soundFontProblem = message
            }
        }
    }

    /// Change the playing bank first. Only a successful install changes the
    /// selection, including when reopening the user's bookmarked file.
    func selectSoundFont(_ choice: SoundFontStore.Source) async {
        guard session.isRunning, !isChangingSoundFont, !isSwitchingMachineType else { return }
        let name = choice == .standard ? StandardSoundFont.fileName
            : URL(fileURLWithPath: soundFonts.customPath).lastPathComponent
        await changeSoundFont(name: name) {
            try await self.soundFonts.select(choice, in: self.session)
        }
    }

    func setSoundFont(_ url: URL) async {
        guard session.isRunning, !isChangingSoundFont, !isSwitchingMachineType else { return }
        if url.standardizedFileURL == soundFonts.standard.url.standardizedFileURL {
            await selectSoundFont(.standard)
            return
        }
        await changeSoundFont(name: url.lastPathComponent) {
            let started = url.startAccessingSecurityScopedResource()
            do {
                let status = try await self.session.setSoundFont(url)
                self.soundFonts.adopt(url, accessStarted: started)
                return status
            } catch {
                if started { url.stopAccessingSecurityScopedResource() }
                throw error
            }
        }
    }

    private func changeSoundFont(name: String, perform: () async throws -> MIDIStatus) async {
        isChangingSoundFont = true
        soundFontProblem = nil
        defer { isChangingSoundFont = false }
        let wasChosen = soundFonts.isChosen
        do {
            let status = try await perform()
            trackMIDIConnection(wasChosen: wasChosen, status: status)
            await updateSoundFontSetting()
            let title = status.name.isEmpty ? name : status.name
            post(Notice(title: String(localized: "SoundFont Loaded"),
                        message: [title, midiRecognitionHint].compactMap { $0 }.joined(separator: "\n"),
                        isError: false, symbol: "pianokeys"))
        } catch {
            guard !Task.isCancelled, !isSwitchingMachineType else { return }
            let reason: String
            if let error = error as? SoundFontError {
                reason = MIDIDisplay.problem(error.info.state, error.info.problem)
                    ?? String(localized: "The file is not a SoundFont NP2A can use.")
            } else if error is StandardSoundFont.Failure {
                reason = String(localized: "The SoundFont did not match the expected file. Try downloading it again.")
            } else {
                reason = Self.describe(error)
            }
            soundFontProblem = reason
            post(Notice(title: String(localized: "SoundFont Not Loaded"),
                        message: joinedSentences([String(localized: "“\(name)”: \(reason)",
                                                         comment: "Notice. Arguments: file name, the reason"),
                                                  soundFonts.isChosen ? String(localized: "The SoundFont in use stays.") : ""]
                                                    .filter { !$0.isEmpty }),
                        isError: false, symbol: "pianokeys", isWarning: true))
        }
    }

    func removeSoundFont() async {
        guard !isChangingSoundFont, soundFonts.source == .custom else { return }
        isChangingSoundFont = true
        defer { isChangingSoundFont = false }
        do {
            if session.isRunning { try await session.setSoundFont(nil) }
            soundFonts.remove()
            midiConnectionStart = nil
            soundFontProblem = nil
            await updateSoundFontSetting()
        } catch {
            show(error)
        }
    }

    func deleteStandardSoundFont() async {
        guard !isChangingSoundFont, soundFontDownload == nil else { return }
        isChangingSoundFont = true
        defer { isChangingSoundFont = false }
        do {
            try await soundFonts.deleteStandard(in: session)
            if soundFonts.source == .standard { midiConnectionStart = nil }
            soundFontProblem = nil
            await updateSoundFontSetting()
        } catch {
            show(error)
        }
    }

    /// Machine > MIDI Panic: every MIDI port lets go of its notes (a port
    /// set to a module is reset).
    func midiPanic() {
        Task {
            do {
                try await session.midiPanic()
            } catch {
                show(error)
            }
        }
    }

    /// Whether Machine > MIDI Panic does something: the machine runs and a
    /// MIDI port is connected.
    var canPanicMIDI: Bool { isRunning && !session.midi.ports.isEmpty }

    /// Report an unusable SoundFont after starting a machine or importing settings.
    @discardableResult
    func reportSoundFontProblem() async -> MIDIStatus? {
        guard hasMIDI, session.isRunning, let status = try? await session.midiStatus() else { return nil }
        if let problem = MIDIDisplay.problem(status.soundFont, status.problem) {
            post(Notice(title: String(localized: "SoundFont Unavailable"),
                        message: joinedSentences([problem, String(localized: "MIDI is silent.")]),
                        isError: false, symbol: "pianokeys", isWarning: true))
        }
        return status
    }
}
