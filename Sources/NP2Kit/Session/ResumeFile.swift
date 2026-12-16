//
// ResumeFile.swift: the machine's state kept from one launch to the next.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// General > Resume the machine where it stopped (NP2kai for Windows:
/// e_resume, flagsave and flagload in np2.cpp): the machine's state is saved
/// when NP2A quits and loaded at the next launch.
///
/// Unlike Windows, the file is removed once it has been loaded, so that a
/// later launch (after a crash, say) never goes back to a state older than
/// the disks it uses. Next to the state, the ResetTracker is kept: settings
/// changed before the quit that waited for a reset still wait after the
/// resume, as the machine runs from the state with the old ones.
public struct ResumeFile: Sendable {
    /// The state (NP2kai statsave format).
    public let url: URL

    public init(url: URL) {
        self.url = url
    }

    /// What waited for a reset at the quit (JSON).
    public var trackerURL: URL {
        url.deletingPathExtension().appendingPathExtension("json")
    }

    /// Whether a state is kept.
    public var exists: Bool {
        FileManager.default.fileExists(atPath: url.path(percentEncoded: false))
    }

    /// Saves the state of session's machine with tracker. The save runs on
    /// the core's thread after the commands before it, a reset under way
    /// included, so the state is never one of a machine in the middle of a
    /// reset. On failure nothing is kept.
    public func save(_ session: EmulatorSession, tracker: ResetTracker) async throws {
        remove()
        do {
            try FileManager.default.createDirectory(at: url.deletingLastPathComponent(),
                                                    withIntermediateDirectories: true)
            try await session.saveState(to: url)
            try JSONEncoder().encode(tracker).write(to: trackerURL, options: .atomic)
        } catch {
            remove()
            throw error
        }
    }

    /// What loading the kept state did.
    public enum Outcome: Equatable, Sendable {
        /// No state was kept.
        case none
        /// The machine runs from the state; the tracker says what waited
        /// for a reset at the quit (nil when that was not kept).
        case resumed(ResetTracker?)
        /// The state could not be used (saved by another build, damaged):
        /// it was removed and the machine reset, so that it starts afresh.
        case discarded
    }

    /// Loads the kept state into session's machine and removes it. Never
    /// throws: a state that cannot be used is dropped.
    public func load(into session: EmulatorSession) async -> Outcome {
        guard exists else {
            remove()
            return .none
        }
        defer { remove() }
        do {
            try await session.loadState(from: url)
        } catch {
            // The core may have read part of it (statsave_load stops at the
            // first bad record): start the machine afresh.
            try? await session.reset()
            return .discarded
        }
        let tracker = (try? Data(contentsOf: trackerURL))
            .flatMap { try? JSONDecoder().decode(ResetTracker.self, from: $0) }
        return .resumed(tracker)
    }

    /// Removes the kept state.
    public func remove() {
        try? FileManager.default.removeItem(at: url)
        try? FileManager.default.removeItem(at: trackerURL)
    }
}
