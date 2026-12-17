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
    /// The machine type the image was last opened with (machine), as
    /// CoreKind's raw value, kept for the PC-9801 machine only: an entry
    /// without it, as every entry from before there were two machine types,
    /// is the PC-9821 machine's. Builds from before read the entries as they
    /// always did (JSONDecoder skips the key they do not know) and drop it
    /// when they write the list again; a value NP2A does not know reads as
    /// the PC-9821 machine, so no entry is ever lost over it.
    var mode: String?

    public init(id: UUID = UUID(), name: String, path: String, kind: DiskImageKind, data: Data,
                machine: CoreKind = .pc9821) {
        self.id = id
        self.name = name
        self.path = path
        self.kind = kind
        self.data = data
        self.machine = machine
    }

    /// The machine type the image was last opened with (recent images; in
    /// the other lists it says nothing).
    public var machine: CoreKind {
        get { mode.flatMap(CoreKind.init(rawValue:)) ?? .pc9821 }
        set { mode = newValue == .pc9821 ? nil : newValue.rawValue }
    }

    /// Whether a recent image opens in a machine type without a question:
    /// it was last opened with that machine type. An image of the other one
    /// asks first whether to switch (the app's Open Recent).
    public func opensWithoutAsking(in machine: CoreKind) -> Bool {
        self.machine == machine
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
///
/// The recent images are shared by both machine types, each with the
/// machine type it was last opened with (DiskBookmark.machine). The mounted images
/// and the bookmarks of files and folders named in np2a.ini (the font file,
/// the shared folder) belong to one machine type, like the section of
/// np2a.ini that names them: the PC-9821 machine's under the keys NP2A has
/// always used (NP2A.mountedImages, NP2A.file.<name>), the PC-9801
/// machine's with ".pc9801" added (NP2A.mountedImages.pc9801,
/// NP2A.file.<name>.pc9801: CoreKind.fileSuffix). Each change writes only
/// the key it changes.
@MainActor
@Observable
public final class BookmarkStore {
    public static let maxRecents = 10

    public private(set) var recents: [DiskBookmark] = []
    public private(set) var mounted: [String: DiskBookmark] = [:]
    /// The machine type whose mounted images, files and folders the store
    /// keeps (setMachine(_:)).
    public private(set) var machine: CoreKind

    @ObservationIgnored private let defaults: any PreferenceStore
    @ObservationIgnored private let keyPrefix: String
    @ObservationIgnored private let recentsKey: String
    @ObservationIgnored private var accessing: [String: URL] = [:]

    /// defaults: where the bookmarks are kept (memory only for previews and
    /// the self-test); machine: the machine type whose mounted images, files
    /// and folders to keep.
    public init(defaults: any PreferenceStore = UserDefaults.standard, keyPrefix: String = "NP2A",
                machine: CoreKind) {
        self.defaults = defaults
        self.keyPrefix = keyPrefix
        self.machine = machine
        recentsKey = keyPrefix + ".recentImages"
        load()
    }

    /// The key of the mounted images of a machine type.
    private func mountedKey(_ machine: CoreKind) -> String {
        keyPrefix + ".mountedImages" + machine.fileSuffix
    }

    /// The key of the file remembered under name for a machine type.
    private func fileKey(_ name: String, _ machine: CoreKind) -> String {
        keyPrefix + ".file." + name + machine.fileSuffix
    }

    /// Switches to the mounted images, files and folders of another machine
    /// type: ends every access the store holds (images, files, folders) and
    /// reads that machine type's mounted images. The recent images stay.
    /// Nothing is written.
    public func setMachine(_ machine: CoreKind) {
        guard machine != self.machine else { return }
        endAllAccess()
        self.machine = machine
        mounted = [:]
        loadMounted()
    }

    // MARK: Bookmarks

    /// A bookmark of url; readOnly makes one whose access allows no writing
    /// (macOS).
    public nonisolated static func makeBookmark(for url: URL, readOnly: Bool = false) throws -> Data {
        #if os(macOS)
        let options: URL.BookmarkCreationOptions = readOnly
            ? [.withSecurityScope, .securityScopeAllowOnlyReadAccess] : [.withSecurityScope]
        return try url.bookmarkData(options: options, includingResourceValuesForKeys: nil, relativeTo: nil)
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

    public static func bookmark(for url: URL, kind: DiskImageKind, machine: CoreKind = .pc9821) throws -> DiskBookmark {
        DiskBookmark(name: url.lastPathComponent, path: url.path, kind: kind, data: try makeBookmark(for: url),
                     machine: machine)
    }

    // MARK: Recents

    /// Puts url at the top of the recent images, as opened with machine
    /// (by default the store's machine type: the one running), replacing
    /// its entry. The other entries stay, whichever machine type they were
    /// opened with.
    public func addRecent(_ url: URL, kind: DiskImageKind, machine: CoreKind? = nil) {
        guard let bookmark = try? Self.bookmark(for: url, kind: kind, machine: machine ?? self.machine) else { return }
        recents.removeAll { $0.path == bookmark.path }
        recents.insert(bookmark, at: 0)
        if recents.count > Self.maxRecents {
            recents.removeLast(recents.count - Self.maxRecents)
        }
        saveRecents()
    }

    public func recents(of kind: DiskImageKind) -> [DiskBookmark] {
        recents.filter { $0.kind == kind }
    }

    public func removeRecent(_ bookmark: DiskBookmark) {
        recents.removeAll { $0.id == bookmark.id }
        saveRecents()
    }

    public func clearRecents() {
        recents.removeAll()
        saveRecents()
    }

    /// Resolves a recent image and starts access to it (for slot). Returns
    /// nil when the file is gone (the entry is removed then). A bookmark
    /// renewed because the file moved keeps the entry's machine type.
    public func open(_ bookmark: DiskBookmark, for slot: MountSlot) -> URL? {
        guard let (url, stale) = Self.resolve(bookmark) else {
            removeRecent(bookmark)
            return nil
        }
        beginAccess(url, for: slot)
        if stale {
            addRecent(url, kind: bookmark.kind, machine: bookmark.machine)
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
        for name in Array(folderAccess.keys) {
            endFolderAccess(name: name)
        }
    }

    /// The folder an open panel starts in to choose the file at path again:
    /// the file's folder, or, where that is gone, the nearest folder above
    /// it that is there. A folder NP2A may not look into counts as there
    /// (the sandbox hides it from NP2A, not from the panel). The file's
    /// folder when no folder above it is found either.
    public nonisolated static func panelFolder(for path: String) -> URL {
        let folder = URL(fileURLWithPath: path).deletingLastPathComponent()
        var candidate = folder
        while candidate.path != "/" {
            if mayBeFolder(candidate.path) { return candidate }
            candidate.deleteLastPathComponent()
        }
        return folder
    }

    /// Whether path names a folder, or something NP2A may not look at.
    nonisolated static func mayBeFolder(_ path: String) -> Bool {
        var info = stat()
        if stat(path, &info) == 0 { return info.st_mode & S_IFMT == S_IFDIR }
        return errno != ENOENT && errno != ENOTDIR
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
        saveMounted()
    }

    public func mountedBookmark(_ slot: MountSlot) -> DiskBookmark? {
        mounted[slot.description]
    }

    /// Resolves every remembered mount and starts access to it. Returns the
    /// URLs by slot. Floppy and CD-ROM slots whose files are gone are
    /// forgotten, and their bookmarks follow a moved file. A hard disk slot
    /// keeps its bookmark until the slot changes (setMounted), and one
    /// renewed because its file moved keeps the path the image was chosen
    /// at: np2a.ini names that path, and the bookmark tells that NP2A chose
    /// the image there (a file not there then was moved or deleted, not
    /// left without access).
    public func restoreMounted() -> [MountSlot: URL] {
        var result: [MountSlot: URL] = [:]
        for (key, bookmark) in mounted {
            guard let slot = MountSlot(key: key) else { continue }
            guard let (url, stale) = Self.resolve(bookmark) else {
                if case .hardDisk = slot { continue }
                mounted.removeValue(forKey: key)
                continue
            }
            beginAccess(url, for: slot)
            if stale, case .hardDisk = slot {
                if let data = try? Self.makeBookmark(for: url) {
                    mounted[key] = DiskBookmark(id: bookmark.id, name: bookmark.name, path: bookmark.path,
                                                kind: bookmark.kind, data: data)
                }
            } else if stale, let refreshed = try? Self.bookmark(for: url, kind: bookmark.kind) {
                mounted[key] = refreshed
            }
            result[slot] = url
        }
        saveMounted()
        return result
    }

    // MARK: Other files

    /// Remembers a file the core reads by path (the font file) under name
    /// for the machine type and starts access to it; nil forgets it and ends
    /// the access.
    public func setFile(_ url: URL?, name: String) {
        let key = fileKey(name, machine)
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
        let key = fileKey(name, machine)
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

    /// Copies the file remembered under name for another machine type to
    /// this one when this one has none (the font file at the first use of
    /// the PC-9801 machine: EmulatorLibrary.firstUseKeys). Starts no access.
    /// Returns whether it copied.
    @discardableResult
    public func copyFile(name: String, from other: CoreKind) -> Bool {
        let key = fileKey(name, machine)
        guard other != machine, defaults.data(forKey: key) == nil,
              let data = defaults.data(forKey: fileKey(name, other)) else { return false }
        defaults.set(data, forKey: key)
        return true
    }

    // MARK: Folders

    /// Access to a remembered folder.
    public enum FolderAccess: Sendable, Equatable {
        case readOnly, readWrite
    }

    @ObservationIgnored private var folderAccess: [String: (mode: FolderAccess, url: URL)] = [:]

    /// The key of a part (".readWrite", ".readOnly", ".path") of the folder
    /// remembered under name for the machine type: the PC-9821 machine's as
    /// NP2A always wrote it, the PC-9801 machine's with ".pc9801" at the end,
    /// as every key of its own.
    private func folderKey(_ name: String, _ part: String) -> String {
        keyPrefix + ".file.folder." + name + part + machine.fileSuffix
    }

    /// Remembers a folder the core opens by path (the shared folder) under
    /// name for the machine type, as two bookmarks: one whose access allows writing and one whose
    /// access does not, so that access can follow what the guest may do
    /// without asking for the folder again. nil forgets the folder. Either
    /// way, access to the folder remembered before ends.
    public func setFolder(_ url: URL?, name: String) {
        endFolderAccess(name: name)
        if let url, let readWrite = try? Self.makeBookmark(for: url),
           let readOnly = try? Self.makeBookmark(for: url, readOnly: true) {
            defaults.set(readWrite, forKey: folderKey(name, ".readWrite"))
            defaults.set(readOnly, forKey: folderKey(name, ".readOnly"))
            defaults.set(url.path(percentEncoded: false), forKey: folderKey(name, ".path"))
        } else {
            for part in [".readWrite", ".readOnly", ".path"] {
                defaults.removeObject(forKey: folderKey(name, part))
            }
        }
    }

    /// The path of the folder remembered under name when it was chosen (or
    /// last found moved), nil when there is none.
    public func folderPath(name: String) -> String? {
        defaults.string(forKey: folderKey(name, ".path"))
    }

    /// The access to the folder remembered under name that is in effect.
    public func folderAccessMode(name: String) -> FolderAccess? {
        folderAccess[name]?.mode
    }

    /// Resolves the folder remembered under name and starts access to it
    /// with mode, ending other access to it. Returns the folder; nil when
    /// none is remembered or it is gone (then it is forgotten). A folder
    /// that moved is remembered at its new path (folderPath).
    public func accessFolder(name: String, mode: FolderAccess) -> URL? {
        if let current = folderAccess[name], current.mode == mode {
            return current.url
        }
        endFolderAccess(name: name)
        let key = folderKey(name, mode == .readWrite ? ".readWrite" : ".readOnly")
        guard let data = defaults.data(forKey: key) else { return nil }
        let bookmark = DiskBookmark(name: name, path: "", kind: .floppy, data: data)
        guard let (url, stale) = Self.resolve(bookmark) else {
            setFolder(nil, name: name)
            return nil
        }
        if url.startAccessingSecurityScopedResource() {
            folderAccess[name] = (mode, url)
        }
        if stale, let refreshed = try? Self.makeBookmark(for: url, readOnly: mode == .readOnly) {
            defaults.set(refreshed, forKey: key)
        }
        if url.path(percentEncoded: false) != folderPath(name: name) {
            defaults.set(url.path(percentEncoded: false), forKey: folderKey(name, ".path"))
        }
        return url
    }

    /// Ends access to the folder remembered under name.
    public func endFolderAccess(name: String) {
        if let current = folderAccess.removeValue(forKey: name) {
            current.url.stopAccessingSecurityScopedResource()
        }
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
        if let data = defaults.data(forKey: recentsKey),
           let value = try? JSONDecoder().decode([DiskBookmark].self, from: data) {
            recents = value
        }
        loadMounted()
    }

    private func loadMounted() {
        if let data = defaults.data(forKey: mountedKey(machine)),
           let value = try? JSONDecoder().decode([String: DiskBookmark].self, from: data) {
            mounted = value
        }
    }

    private func saveRecents() {
        if let data = try? JSONEncoder().encode(recents) {
            defaults.set(data, forKey: recentsKey)
        }
    }

    private func saveMounted() {
        if let data = try? JSONEncoder().encode(mounted) {
            defaults.set(data, forKey: mountedKey(machine))
        }
    }
}
