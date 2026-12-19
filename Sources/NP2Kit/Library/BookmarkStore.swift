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
    /// A sheet or descriptor may reference a second file outside the
    /// sandbox. Only the track the user chose gets a read-only bookmark.
    var cdTrack: Data?

    fileprivate func matches(_ other: String) -> Bool {
        DiskImageKind.samePath(path, other)
    }
    /// Only a mounted floppy carries the user's Write Protect switch.
    public fileprivate(set) var isWriteProtected = false
    /// Open Recent asks before opening an image in a new machine mode.
    public fileprivate(set) var machines: Set<CoreKind>

    public init(id: UUID = UUID(), name: String, path: String, kind: DiskImageKind, data: Data,
                machines: Set<CoreKind>) {
        self.id = id
        self.name = name
        self.path = path
        self.kind = kind
        self.data = data
        self.machines = machines
    }

    /// What opening the recent image in the machine type current takes
    /// (the app's Open Recent).
    public func opening(in current: CoreKind) -> RecentOpening {
        let usable = CoreCatalog(current).canUse(kind)
        if usable && machines.contains(current) {
            return .opens
        }
        return .asks(target: current.other, canOpenHere: usable)
    }
}

/// What opening a recent image takes (DiskBookmark.opening(in:)).
public enum RecentOpening: Sendable, Equatable {
    /// It opens at once: it has been opened in the machine type that runs,
    /// which can use it.
    case opens
    /// A question first, which offers to switch to target and open it there
    /// and, when canOpenHere, to open it in the machine type that runs: an
    /// image only ever opened in the other machine type (it may be set up
    /// for that one), or one the machine type that runs cannot use at all
    /// (a CD-ROM image in the PC-9801 machine, which has no CD-ROM drive),
    /// whatever it was opened in.
    case asks(target: CoreKind, canOpenHere: Bool)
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

/// A state refers to the image by its original path. Do not resume into a
/// different disk just because its bookmark followed the file to a new name.
public struct StateImageUnavailable: Error, Equatable, Sendable {
    public let path: String
}

/// Keeps security-scoped bookmarks of recently used images and of the
/// images that are mounted (floppies, CD) or configured (hard disks), so
/// that the sandboxed app can open them again after a relaunch. Also holds
/// the security-scoped access of every image in use.
///
/// Both modes share recent images. Each mode has its own mounted disks,
/// font file and shared folder, keyed using CoreKind.fileSuffix.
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
    nonisolated static func resolveData(_ data: Data) -> (url: URL, isStale: Bool)? {
        var stale = false
        #if os(macOS)
        let options: URL.BookmarkResolutionOptions = [.withSecurityScope, .withoutUI]
        #else
        let options: URL.BookmarkResolutionOptions = [.withoutUI]
        #endif
        guard let url = try? URL(resolvingBookmarkData: data, options: options,
                                 relativeTo: nil, bookmarkDataIsStale: &stale) else { return nil }
        return (url, stale)
    }

    private static func bookmark(for url: URL, kind: DiskImageKind, machines: Set<CoreKind>) throws -> DiskBookmark {
        DiskBookmark(name: url.lastPathComponent, path: url.path, kind: kind, data: try makeBookmark(for: url),
                     machines: machines)
    }

    // MARK: Recents

    /// Puts url at the top of the recent images, as opened in machine (by
    /// default the store's machine type: the one running), replacing its
    /// entry: the machine types the entry was opened in before stay
    /// recorded (DiskBookmark.machines).
    public func addRecent(_ url: URL, kind: DiskImageKind, machine: CoreKind? = nil) {
        guard let bookmark = try? Self.bookmark(for: url, kind: kind, machines: [machine ?? self.machine]) else { return }
        insertRecent(bookmark)
    }

    /// Puts bookmark at the top of the recent images in place of the entry
    /// of its path, with that entry's machine types too.
    private func insertRecent(_ bookmark: DiskBookmark) {
        var bookmark = bookmark
        for previous in recents where previous.matches(bookmark.path) {
            bookmark.machines.formUnion(previous.machines)
        }
        recents.removeAll { $0.matches(bookmark.path) }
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

    /// Resolves a recent image. A slot starts access immediately. Omit
    /// the slot to keep the current mount until replaceMount succeeds. Returns
    /// nil when the file is gone (the entry is removed then). A bookmark
    /// renewed because the file moved keeps the machine types of the entry
    /// (the app records the machine type it opens the image in only once
    /// the image is in).
    public func open(_ bookmark: DiskBookmark, for slot: MountSlot? = nil) -> URL? {
        guard let (url, stale) = Self.resolveData(bookmark.data) else {
            removeRecent(bookmark)
            return nil
        }
        if let slot { beginAccess(url, for: slot) }
        let temporary = stale && slot == nil && url.startAccessingSecurityScopedResource()
        defer { if temporary { url.stopAccessingSecurityScopedResource() } }
        if stale, var renewed = try? Self.bookmark(for: url, kind: bookmark.kind, machines: bookmark.machines) {
            renewed.cdTrack = bookmark.cdTrack
            recents.removeAll { $0.id == bookmark.id }
            insertRecent(renewed)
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
        if slot == .cdrom { endAccess(forKey: "cd.track") }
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

    /// Replacing an active image would leave the guest writing to the old
    /// file while the next launch opens the new, blank one. Include both
    /// the configured images and the ones in use before a pending reset.
    public func wouldReplaceMountedImage(_ url: URL, in session: EmulatorSession) async throws -> Bool {
        var target = stat()
        guard stat(url.path, &target) == 0 else { return false }
        func matches(_ path: String) -> Bool {
            var original = stat()
            return DiskImageKind.samePath(url.path, path)
                || (stat(path, &original) == 0 && original.st_ino == target.st_ino && original.st_dev == target.st_dev)
        }
        for bookmark in mounted.values {
            if matches(bookmark.path) { return true }
            if let data = bookmark.cdTrack, let (track, _) = Self.resolveData(data), matches(track.path) { return true }
        }
        guard session.isRunning else { return false }
        let active = try await session.perform { try $0.imagesInUse() }
        return active.contains { matches($0.path) }
    }

    func rememberedTrack(for disc: URL) -> URL? {
        let entry = mountedBookmark(.cdrom)
        let previous = entry?.matches(disc.path) == true ? entry : recents.first { $0.kind == .cdrom && $0.matches(disc.path) }
        guard let data = previous?.cdTrack else { return nil }
        return Self.resolveData(data)?.url
    }

    /// Keep the previous image accessible until the core accepts the new
    /// one. Balance every access, including a second open of the same URL.
    public func replaceMount(_ url: URL?, slot: MountSlot, kind: DiskImageKind, readOnly: Bool = false,
                             cdTrack: URL? = nil,
                             change: @MainActor () async throws -> Void) async throws {
        let owner = machine
        let track = slot == .cdrom ? url.flatMap { cdTrack ?? rememberedTrack(for: $0) } : nil
        let trackStarted = track?.startAccessingSecurityScopedResource() == true
        let started = url?.startAccessingSecurityScopedResource() == true
        do {
            try await change()
            guard machine == owner else { throw CancellationError() }
        } catch {
            if started { url?.stopAccessingSecurityScopedResource() }
            if trackStarted { track?.stopAccessingSecurityScopedResource() }
            throw error
        }
        endAccess(for: slot)
        if started { accessing[slot.description] = url }
        if trackStarted { accessing["cd.track"] = track }
        setMounted(url, slot: slot, kind: kind, readOnly: readOnly, cdTrack: track)
        if var recent = mountedBookmark(slot) {
            recent.isWriteProtected = false
            insertRecent(recent)
        }
    }

    /// Remembers that url is mounted in slot (or forgets the slot with nil).
    public func setMounted(_ url: URL?, slot: MountSlot, kind: DiskImageKind, readOnly: Bool = false,
                           cdTrack: URL? = nil) {
        if let url, var bookmark = try? Self.bookmark(for: url, kind: kind, machines: [machine]) {
            bookmark.isWriteProtected = kind == .floppy && readOnly
            if slot == .cdrom, let cdTrack { bookmark.cdTrack = try? Self.makeBookmark(for: cdTrack, readOnly: true) }
            mounted[slot.description] = bookmark
        } else {
            mounted.removeValue(forKey: slot.description)
        }
        saveMounted()
    }

    public func mountedBookmark(_ slot: MountSlot) -> DiskBookmark? {
        mounted[slot.description]
    }

    public func setWriteProtection(_ protect: Bool, drive: Int) {
        let key = MountSlot.floppy(drive).description
        guard let existing = mounted[key], existing.isWriteProtected != protect else { return }
        mounted[key]?.isWriteProtected = protect
        saveMounted()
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
            guard let (url, stale) = Self.resolveData(bookmark.data) else {
                if case .hardDisk = slot { continue }
                mounted.removeValue(forKey: key)
                continue
            }
            beginAccess(url, for: slot)
            if stale, case .hardDisk = slot {
                if let data = try? Self.makeBookmark(for: url) {
                    mounted[key]?.data = data
                }
            } else if stale, var refreshed = try? Self.bookmark(for: url, kind: bookmark.kind, machines: [machine]) {
                refreshed.isWriteProtected = bookmark.isWriteProtected
                refreshed.cdTrack = bookmark.cdTrack
                mounted[key] = refreshed
            }
            if slot == .cdrom, let data = bookmark.cdTrack, let (track, moved) = Self.resolveData(data) {
                beginAccess(track, forKey: "cd.track")
                if moved, let renewed = try? Self.makeBookmark(for: track, readOnly: true) {
                    mounted[key]?.cdTrack = renewed
                }
            }
            result[slot] = url
        }
        saveMounted()
        return result
    }

    // MARK: Manual state slots

    /// A slot can outlive both a disk change and the recent-items list.
    /// Keep its grants outside the portable NP2kai file. A file replaced by
    /// hand must not inherit these grants.
    private struct SlotMedia: Codable {
        struct Identity: Codable, Equatable {
            let inode: UInt64
            let seconds: Int
            let nanoseconds: Int
            let size: Int64

            init?(_ url: URL) {
                var info = stat()
                guard stat(url.path, &info) == 0 else { return nil }
                inode = info.st_ino
                seconds = info.st_mtimespec.tv_sec
                nanoseconds = info.st_mtimespec.tv_nsec
                size = info.st_size
            }
        }
        let file: Identity
        let images: [DiskBookmark]
    }

    private func stateKey(_ url: URL) -> String {
        keyPrefix + ".stateImages." + url.lastPathComponent
    }

    public func saveSlot(from session: EmulatorSession, to url: URL) async throws {
        let owner = machine
        guard session.kind == owner else { throw EmulatorSessionError.cancelled }
        let images = try await session.saveStateAndReadImages(to: url)
        guard machine == owner, let file = SlotMedia.Identity(url) else { return }
        let bookmarks = images.compactMap { image -> DiskBookmark? in
            let kind: DiskImageKind = image.kind == "hdd" ? .hardDisk : image.kind == "cd" ? .cdrom : .floppy
            if var known = mounted.values.first(where: { $0.kind == kind && $0.matches(image.path) }) {
                known.path = image.path
                return known
            }
            return try? Self.bookmark(for: URL(fileURLWithPath: image.path), kind: kind, machines: [owner])
        }
        let data = try? JSONEncoder().encode(SlotMedia(file: file, images: bookmarks))
        defaults.set(data, forKey: stateKey(url))
    }

    public func loadSlot(into session: EmulatorSession, from url: URL) async throws {
        let owner = machine
        guard session.kind == owner else { throw EmulatorSessionError.cancelled }
        var temporary: [URL] = []
        defer { for image in temporary { image.stopAccessingSecurityScopedResource() } }
        var resolved: [String: URL] = [:]
        var hardDisks: [URL] = []
        var cdTrack: URL?
        if let data = defaults.data(forKey: stateKey(url)),
           let media = try? JSONDecoder().decode(SlotMedia.self, from: data),
           media.file == SlotMedia.Identity(url) {
            for bookmark in media.images {
                guard let (image, _) = Self.resolveData(bookmark.data), bookmark.matches(image.path) else {
                    throw StateImageUnavailable(path: bookmark.path)
                }
                if image.startAccessingSecurityScopedResource() { temporary.append(image) }
                if bookmark.kind == .cdrom, let trackData = bookmark.cdTrack {
                    guard let track = Self.resolveData(trackData)?.url else {
                        throw StateImageUnavailable(path: bookmark.path)
                    }
                    if track.startAccessingSecurityScopedResource() { temporary.append(track) }
                    guard FileManager.default.isReadableFile(atPath: track.path) else {
                        throw StateImageUnavailable(path: track.path)
                    }
                    cdTrack = track
                }
                guard FileManager.default.isReadableFile(atPath: bookmark.path) else {
                    throw StateImageUnavailable(path: bookmark.path)
                }
                resolved[bookmark.path] = image
                if bookmark.kind == .hardDisk { hardDisks.append(image) }
            }
        }
        let drives = try await session.loadStateAndReadDrives(from: url)
        guard machine == owner else { throw EmulatorSessionError.cancelled }
        // The configured HDD paths still apply on reset. Active disks can
        // differ, so keep their access separately until that reset.
        endStateDiskAccess()
        for (index, image) in hardDisks.enumerated() {
            beginAccess(image, forKey: "state.hdd\(index)")
        }
        func reconcile(_ slot: MountSlot, kind: DiskImageKind, path: String?, protect: Bool = false) {
            if mountedBookmark(slot)?.path == path, slot != .cdrom || cdTrack == nil {
                if case .floppy(let drive) = slot { setWriteProtection(protect, drive: drive) }
                return
            }
            let image = path.map { resolved[$0] ?? URL(fileURLWithPath: $0) }
            if let image { beginAccess(image, for: slot) } else { endAccess(for: slot) }
            if slot == .cdrom, image != nil, let cdTrack { beginAccess(cdTrack, forKey: "cd.track") }
            setMounted(image, slot: slot, kind: kind, readOnly: protect, cdTrack: cdTrack)
        }
        for (drive, disk) in drives.floppies.enumerated() {
            reconcile(.floppy(drive), kind: .floppy, path: disk.path, protect: disk.isReadOnly)
        }
        if owner == .pc9821 { reconcile(.cdrom, kind: .cdrom, path: drives.cd) }
    }

    public func endStateDiskAccess() {
        for key in Array(accessing.keys) where key.hasPrefix("state.hdd") { endAccess(forKey: key) }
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
        guard let (url, stale) = Self.resolveData(data) else {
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
        guard let (url, stale) = Self.resolveData(data) else {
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
