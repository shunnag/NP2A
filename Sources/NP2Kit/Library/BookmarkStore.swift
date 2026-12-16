//
// BookmarkStore.swift: recent images and mounted images across launches.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Observation

/// A remembered disk image: a bookmark plus what is needed to show it.
public struct DiskBookmark: Codable, Sendable, Hashable, Identifiable {
    public var id: UUID
    public var name: String
    /// Path when the bookmark was made (for display and as a fallback).
    public var path: String
    public var kind: DiskImageKind
    public var data: Data

    public init(id: UUID = UUID(), name: String, path: String, kind: DiskImageKind, data: Data) {
        self.id = id
        self.name = name
        self.path = path
        self.kind = kind
        self.data = data
    }
}

/// Where a mounted image is.
public enum MountSlot: Hashable, Sendable, CustomStringConvertible {
    case floppy(Int)
    case hardDisk(DiskSlot)
    case cdrom

    public var description: String {
        switch self {
        case .floppy(let n): "fdd\(n)"
        case .hardDisk(.ide(let n)): "ide\(n)"
        case .hardDisk(.scsi(let n)): "scsi\(n)"
        case .cdrom: "cd"
        }
    }

    init?(key: String) {
        func number(_ prefix: String) -> Int? {
            key.hasPrefix(prefix) ? Int(key.dropFirst(prefix.count)) : nil
        }
        if key == "cd" { self = .cdrom }
        else if let n = number("fdd") { self = .floppy(n) }
        else if let n = number("ide") { self = .hardDisk(.ide(n)) }
        else if let n = number("scsi") { self = .hardDisk(.scsi(n)) }
        else { return nil }
    }
}

/// Keeps security-scoped bookmarks of recently used images and of the
/// images that are mounted (floppies, CD) or configured (hard disks), so
/// that the sandboxed app can open them again after a relaunch. Also holds
/// the security-scoped access of every image in use.
@MainActor
@Observable
public final class BookmarkStore {
    public static let maxRecents = 10

    public private(set) var recents: [DiskBookmark] = []
    public private(set) var mounted: [String: DiskBookmark] = [:]

    @ObservationIgnored private let defaults: UserDefaults
    @ObservationIgnored private let recentsKey: String
    @ObservationIgnored private let mountedKey: String
    @ObservationIgnored private var accessing: [String: URL] = [:]
    @ObservationIgnored private let fileKeyPrefix: String

    public init(defaults: UserDefaults = .standard, keyPrefix: String = "NP2A") {
        self.defaults = defaults
        recentsKey = keyPrefix + ".recentImages"
        mountedKey = keyPrefix + ".mountedImages"
        fileKeyPrefix = keyPrefix + ".file."
        load()
    }

    // MARK: Bookmarks

    public nonisolated static func makeBookmark(for url: URL) throws -> Data {
        #if os(macOS)
        return try url.bookmarkData(options: [.withSecurityScope], includingResourceValuesForKeys: nil, relativeTo: nil)
        #else
        return try url.bookmarkData(options: [], includingResourceValuesForKeys: nil, relativeTo: nil)
        #endif
    }

    /// Resolves a bookmark. The URL still needs startAccessing... before use.
    public nonisolated static func resolve(_ bookmark: DiskBookmark) -> (url: URL, isStale: Bool)? {
        var stale = false
        #if os(macOS)
        let options: URL.BookmarkResolutionOptions = [.withSecurityScope, .withoutUI]
        #else
        let options: URL.BookmarkResolutionOptions = [.withoutUI]
        #endif
        guard let url = try? URL(resolvingBookmarkData: bookmark.data, options: options,
                                 relativeTo: nil, bookmarkDataIsStale: &stale) else { return nil }
        return (url, stale)
    }

    public static func bookmark(for url: URL, kind: DiskImageKind) throws -> DiskBookmark {
        DiskBookmark(name: url.lastPathComponent, path: url.path, kind: kind, data: try makeBookmark(for: url))
    }

    // MARK: Recents

    /// Puts url at the top of the recent images.
    public func addRecent(_ url: URL, kind: DiskImageKind) {
        guard let bookmark = try? Self.bookmark(for: url, kind: kind) else { return }
        recents.removeAll { $0.path == bookmark.path }
        recents.insert(bookmark, at: 0)
        if recents.count > Self.maxRecents {
            recents.removeLast(recents.count - Self.maxRecents)
        }
        save()
    }

    public func recents(of kind: DiskImageKind) -> [DiskBookmark] {
        recents.filter { $0.kind == kind }
    }

    public func removeRecent(_ bookmark: DiskBookmark) {
        recents.removeAll { $0.id == bookmark.id }
        save()
    }

    public func clearRecents() {
        recents.removeAll()
        save()
    }

    /// Resolves a recent image and starts access to it (for slot). Returns
    /// nil when the file is gone (the entry is removed then).
    public func open(_ bookmark: DiskBookmark, for slot: MountSlot) -> URL? {
        guard let (url, stale) = Self.resolve(bookmark) else {
            removeRecent(bookmark)
            return nil
        }
        beginAccess(url, for: slot)
        if stale {
            addRecent(url, kind: bookmark.kind)
        }
        return url
    }

    // MARK: Access

    /// Starts security-scoped access to url on behalf of slot, ending the
    /// slot's previous access.
    public func beginAccess(_ url: URL, for slot: MountSlot) {
        endAccess(for: slot)
        if url.startAccessingSecurityScopedResource() {
            accessing[slot.description] = url
        }
    }

    public func endAccess(for slot: MountSlot) {
        if let url = accessing.removeValue(forKey: slot.description) {
            url.stopAccessingSecurityScopedResource()
        }
    }

    public func endAllAccess() {
        for url in accessing.values {
            url.stopAccessingSecurityScopedResource()
        }
        accessing.removeAll()
    }

    /// Whether the image can be opened for writing; inserting falls back to
    /// read-only otherwise.
    public nonisolated static func isWritable(_ url: URL) -> Bool {
        FileManager.default.isWritableFile(atPath: url.path)
    }

    // MARK: Mounted images

    /// Remembers that url is mounted in slot (or forgets the slot with nil).
    public func setMounted(_ url: URL?, slot: MountSlot, kind: DiskImageKind) {
        if let url, let bookmark = try? Self.bookmark(for: url, kind: kind) {
            mounted[slot.description] = bookmark
        } else {
            mounted.removeValue(forKey: slot.description)
        }
        save()
    }

    public func mountedBookmark(_ slot: MountSlot) -> DiskBookmark? {
        mounted[slot.description]
    }

    /// Resolves every remembered mount and starts access to it. Returns the
    /// URLs by slot; slots whose files are gone are forgotten.
    public func restoreMounted() -> [MountSlot: URL] {
        var result: [MountSlot: URL] = [:]
        for (key, bookmark) in mounted {
            guard let slot = MountSlot(key: key) else { continue }
            guard let (url, stale) = Self.resolve(bookmark) else {
                mounted.removeValue(forKey: key)
                continue
            }
            beginAccess(url, for: slot)
            if stale, let refreshed = try? Self.bookmark(for: url, kind: bookmark.kind) {
                mounted[key] = refreshed
            }
            result[slot] = url
        }
        save()
        return result
    }

    // MARK: Other files

    /// Remembers a file the core reads by path (the font file) under name
    /// and starts access to it; nil forgets it and ends the access.
    public func setFile(_ url: URL?, name: String) {
        let key = fileKeyPrefix + name
        endAccess(forKey: "file:" + name)
        if let url, let data = try? Self.makeBookmark(for: url) {
            defaults.set(data, forKey: key)
            beginAccess(url, forKey: "file:" + name)
        } else {
            defaults.removeObject(forKey: key)
        }
    }

    /// Resolves the file remembered under name and starts access to it; nil
    /// when there is none or it is gone (then it is forgotten).
    public func restoreFile(name: String) -> URL? {
        let key = fileKeyPrefix + name
        guard let data = defaults.data(forKey: key) else { return nil }
        let bookmark = DiskBookmark(name: name, path: "", kind: .floppy, data: data)
        guard let (url, stale) = Self.resolve(bookmark) else {
            defaults.removeObject(forKey: key)
            return nil
        }
        beginAccess(url, forKey: "file:" + name)
        if stale, let refreshed = try? Self.makeBookmark(for: url) {
            defaults.set(refreshed, forKey: key)
        }
        return url
    }

    private func beginAccess(_ url: URL, forKey key: String) {
        endAccess(forKey: key)
        if url.startAccessingSecurityScopedResource() {
            accessing[key] = url
        }
    }

    private func endAccess(forKey key: String) {
        if let url = accessing.removeValue(forKey: key) {
            url.stopAccessingSecurityScopedResource()
        }
    }

    // MARK: Persistence

    private func load() {
        let decoder = JSONDecoder()
        if let data = defaults.data(forKey: recentsKey),
           let value = try? decoder.decode([DiskBookmark].self, from: data) {
            recents = value
        }
        if let data = defaults.data(forKey: mountedKey),
           let value = try? decoder.decode([String: DiskBookmark].self, from: data) {
            mounted = value
        }
    }

    private func save() {
        let encoder = JSONEncoder()
        if let data = try? encoder.encode(recents) {
            defaults.set(data, forKey: recentsKey)
        }
        if let data = try? encoder.encode(mounted) {
            defaults.set(data, forKey: mountedKey)
        }
    }
}
