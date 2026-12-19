//
// SoundFontStore.swift: the SoundFont the MIDI boards play through.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Observation

/// One choice for both modes. The standard bank lives in Application
/// Support. Switching to it retains the user's path and read-only grant.
/// Each core's sf2_file mirrors the active selection.
@MainActor
@Observable
public final class SoundFontStore {
    public enum Source: String, Sendable { case standard, custom }

    public let standard: StandardSoundFont
    public private(set) var source: Source
    public private(set) var customPath: String
    public private(set) var hasStandard = false
    private var customSize: UInt64?

    @ObservationIgnored private let defaults: any PreferenceStore
    @ObservationIgnored private let sourceKey: String
    @ObservationIgnored private let pathKey: String
    @ObservationIgnored private let bookmarkKey: String
    @ObservationIgnored private var accessing: URL?

    public init(defaults: any PreferenceStore = UserDefaults.standard, keyPrefix: String = "NP2A",
                standard: StandardSoundFont = StandardSoundFont(baseDirectory: EmulatorLibrary.standard().baseDirectory)) {
        self.defaults = defaults
        self.standard = standard
        sourceKey = keyPrefix + ".soundFont.source"
        pathKey = keyPrefix + ".soundFont.path"
        bookmarkKey = keyPrefix + ".soundFont.bookmark"
        source = defaults.string(forKey: sourceKey).flatMap(Source.init(rawValue:)) ?? .standard
        customPath = defaults.string(forKey: pathKey) ?? ""
    }

    /// Empty explicitly disables the synth, even if a mode's ini names a file.
    public var path: String {
        switch source {
        case .standard: hasStandard ? standard.url.path(percentEncoded: false) : ""
        case .custom: customPath
        }
    }

    public var isChosen: Bool { !path.isEmpty }

    public var fileName: String? {
        isChosen ? URL(fileURLWithPath: path).lastPathComponent : nil
    }

    public var fileSize: UInt64? {
        switch source {
        case .standard: hasStandard ? UInt64(standard.expectedSize) : nil
        case .custom: customSize
        }
    }

    public var hasAccess: Bool { accessing != nil }

    /// Called before a core starts, including before loading a resume state.
    /// No download, prompt or new file grant is needed on launch.
    public func prepareForLaunch() async {
        let installed = await standard.isInstalled()
        guard !Task.isCancelled else { return }
        hasStandard = installed
        if source == .custom { restoreAccess() }
    }

    /// Install between frames before changing the persisted choice. A failed
    /// load keeps the previous synth and its security scope.
    @discardableResult
    public func select(_ choice: Source, in session: EmulatorSession) async throws -> MIDIStatus {
        let file: URL
        switch choice {
        case .standard:
            let installed = await standard.isInstalled()
            try Task.checkCancellation()
            hasStandard = installed
            guard installed else { throw StandardSoundFont.Failure.invalidFile }
            file = standard.url
        case .custom:
            guard !customPath.isEmpty else { throw CocoaError(.fileNoSuchFile) }
            file = restoreAccess() ?? URL(fileURLWithPath: customPath)
        }
        do {
            let status = try await session.setSoundFont(file)
            if choice == .standard { endAccess() }
            selectSource(choice)
            return status
        } catch {
            if source == .standard { endAccess() }
            throw error
        }
    }

    /// Remove only the bank managed by the app. The user's own file and
    /// bookmark stay intact even if they are in the same directory.
    public func deleteStandard(in session: EmulatorSession) async throws {
        guard hasStandard else { return }
        let fm = FileManager.default
        if fm.fileExists(atPath: standard.url.path) {
            let matches = await standard.isInstalled()
            try Task.checkCancellation()
            guard matches else { throw CocoaError(.fileReadCorruptFile) }
        }
        if source == .standard { try await session.setSoundFont(nil) }
        do {
            try fm.removeItem(at: standard.url)
        } catch CocoaError.fileNoSuchFile {
            // Already removed in Finder.
        } catch {
            if source == .standard { _ = try? await session.setSoundFont(standard.url) }
            throw error
        }
        hasStandard = false
        if let notice = standard.notice, fm.contentsEqual(atPath: notice.path, andPath: standard.installedNotice.path) {
            try? fm.removeItem(at: standard.installedNotice)
        }
    }

    /// Access is valid only at the remembered path. The user must choose
    /// a moved file again. Avoid blocking the synth on undownloaded files.
    @discardableResult
    public func restoreAccess() -> URL? {
        guard !customPath.isEmpty else { return nil }
        if let accessing, accessing.path(percentEncoded: false) == customPath { return accessing }
        endAccess()
        guard let data = defaults.data(forKey: bookmarkKey),
              let (url, stale) = BookmarkStore.resolveData(data),
              url.path(percentEncoded: false) == customPath else { return nil }
        guard url.startAccessingSecurityScopedResource() else { return nil }
        guard Self.isLocal(url) else {
            url.stopAccessingSecurityScopedResource()
            return nil
        }
        accessing = url
        customSize = Self.size(of: url)
        if stale, let renewed = try? BookmarkStore.makeBookmark(for: url, readOnly: true) {
            defaults.set(renewed, forKey: bookmarkKey)
        }
        return url
    }

    /// Take over the panel's access after the session accepts the new file.
    public func adopt(_ url: URL, accessStarted: Bool) {
        let previous = accessing
        accessing = accessStarted || url.startAccessingSecurityScopedResource() ? url : nil
        let bookmark = try? BookmarkStore.makeBookmark(for: url, readOnly: true)
        defaults.set(bookmark, forKey: bookmarkKey)
        setCustomPath(url.path(percentEncoded: false))
        customSize = Self.size(of: url)
        previous?.stopAccessingSecurityScopedResource()
    }

    public func remove() {
        guard source == .custom else { return }
        remember(path: "")
    }

    /// Importing a path grants no new access. Reimporting an existing
    /// selection preserves its grant, including after a switch to FluidR3.
    public func remember(path newPath: String) {
        if hasStandard, newPath == standard.url.path(percentEncoded: false) {
            endAccess()
            selectSource(.standard)
        } else if newPath == customPath {
            selectSource(.custom)
            restoreAccess()
        } else {
            endAccess()
            defaults.removeObject(forKey: bookmarkKey)
            setCustomPath(newPath)
        }
    }

    public func endAccess() {
        accessing?.stopAccessingSecurityScopedResource()
        accessing = nil
        customSize = nil
    }

    private func selectSource(_ choice: Source) {
        source = choice
        defaults.set(choice.rawValue, forKey: sourceKey)
    }

    private func setCustomPath(_ value: String) {
        customPath = value
        defaults.set(value.isEmpty ? nil : value, forKey: pathKey)
        selectSource(.custom)
    }

    private nonisolated static func size(of url: URL) -> UInt64? {
        (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize).flatMap { $0.map(UInt64.init) }
    }

    nonisolated static func isLocal(_ url: URL) -> Bool {
        var info = stat()
        guard stat(url.path(percentEncoded: false), &info) == 0 else { return true }
        #if os(macOS)
        return info.st_flags & UInt32(SF_DATALESS) == 0
        #else
        return true
        #endif
    }
}
