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
/// A state holds the machine as it was, the disk controllers' view of the
/// disks included, but not the disks: loading it over a disk image that
/// changed since (written by another program, restored from a backup,
/// replaced) would have the guest write to a file system it no longer knows,
/// and damage it. So the record next to the state names every image the
/// state uses, with its size and modification time once NP2A had stopped
/// and closed them, and a state whose images are not exactly those at the
/// next launch is dropped, never loaded (unlike Windows, which loads it
/// after a warning).
///
/// The state is written last, after the machine has stopped and the record
/// is in place, so a crash on the way out leaves no state; and the files are
/// removed once the state has been loaded or dropped, so that a later launch
/// (after a crash, say) never goes back to a state older than the disks it
/// uses. The record also keeps the ResetTracker: settings changed before
/// the quit that waited for a reset still wait after the resume, as the
/// machine runs from the state with the old ones.
///
/// Each machine type has its own file (EmulatorLibrary.resumeFile(kind:)),
/// and the record names the machine type (mode: "pc9801"; a record without
/// it, as every record before the PC-9801 machine type, is the PC-9821
/// machine's). A file is used only with a session of its machine type, and
/// a state or record of another machine type is never loaded, written over
/// or removed by it (Outcome.otherMachineType, MachineTypeMismatch).
public struct ResumeFile: Sendable {
    /// The state (NP2kai statsave format).
    public let url: URL
    /// The machine type whose state the file keeps.
    public let kind: CoreKind

    public init(url: URL, kind: CoreKind) {
        self.url = url
        self.kind = kind
    }

    /// The record (JSON): the images the state uses and what waited for a
    /// reset at the quit.
    public var recordURL: URL {
        url.deletingPathExtension().appendingPathExtension("json")
    }

    /// The state while it is written, until the record is in place.
    var partialURL: URL {
        url.appendingPathExtension("partial")
    }

    /// Whether a state is kept.
    public var exists: Bool {
        FileManager.default.fileExists(atPath: url.path(percentEncoded: false))
    }

    /// A drive that holds an image.
    public enum ImageSlot: Hashable, Sendable {
        case floppy(Int)
        case hardDisk(DiskSlot)
        /// The CD-ROM drive, at an IDE unit.
        case cdrom(unit: Int)

        /// From the core's unit and kind (EmulatorCore.ImageInUse).
        init?(unit: String, kind: String) {
            func number(after prefix: String) -> Int? {
                unit.hasPrefix(prefix) ? Int(unit.dropFirst(prefix.count)) : nil
            }
            if let drive = number(after: "fdd") {
                self = .floppy(drive)
            } else if let ide = number(after: "ide") {
                self = kind == "cd" ? .cdrom(unit: ide) : .hardDisk(.ide(ide))
            } else if let id = number(after: "scsi") {
                self = .hardDisk(.scsi(id))
            } else {
                return nil
            }
        }
    }

    /// What became of an image the state uses, or of a drive, since the
    /// state was saved.
    public struct ImageChange: Equatable, Sendable {
        public enum Kind: Equatable, Sendable {
            /// The file is gone.
            case missing
            /// The file's size or modification time differs (it was
            /// written, restored or replaced).
            case modified
            /// The drive no longer holds the image (it holds another one,
            /// or none).
            case removed
            /// The drive holds an image it did not hold.
            case added
        }

        /// The drive (nil: a unit NP2A does not know).
        public var slot: ImageSlot?
        public var path: String
        public var kind: Kind
    }

    /// An image as the record keeps it.
    struct ImageRecord: Codable, Equatable, Sendable {
        var unit: String
        var kind: String
        var path: String
        var size: Int64
        var modifiedSeconds: Int64
        var modifiedNanoseconds: Int64
        var device: Int64
        var inode: UInt64

        /// The file as it is now; nil when it cannot be found.
        init?(_ image: EmulatorCore.ImageInUse) {
            var info = stat()
            guard stat(image.path, &info) == 0 else { return nil }
            unit = image.unit
            kind = image.kind
            path = image.path
            size = Int64(info.st_size)
            modifiedSeconds = Int64(info.st_mtimespec.tv_sec)
            modifiedNanoseconds = Int64(info.st_mtimespec.tv_nsec)
            device = Int64(info.st_dev)
            inode = UInt64(info.st_ino)
        }

        /// Whether now is the same file, unchanged. The device number of a
        /// volume can change when it is mounted again (an external disk),
        /// so the inode counts only on the same one.
        func isUnchanged(_ now: ImageRecord) -> Bool {
            size == now.size && modifiedSeconds == now.modifiedSeconds
                && modifiedNanoseconds == now.modifiedNanoseconds
                && (device != now.device || inode == now.inode)
        }
    }

    struct Record: Codable, Sendable {
        static let currentVersion = 2
        var version: Int
        /// The machine type (CoreKind's raw value), written for the PC-9801
        /// machine only: a record without it is the PC-9821 machine's, so a
        /// PC-9821 record is the same as before there were two, and builds
        /// from before read it as theirs (JSONDecoder skips the unknown key
        /// in a PC-9801 record, which they never look for).
        var mode: String?
        var tracker: ResetTracker
        var images: [ImageRecord]

        /// The machine type the record is of; nil for a name NP2A does not
        /// know.
        var machineType: CoreKind? { mode.map { CoreKind(rawValue: $0) } ?? .pc9821 }
    }

    /// Saves the state of session's machine with tracker, and stops the
    /// session. The machine is paused, and the state saved on the core's
    /// thread after the commands before it (a reset under way included), with
    /// the list of the images it uses; the session then stops, which closes
    /// the images (the core writes what it still holds), and the record gets
    /// their size and modification time. The state is moved into place last.
    /// On failure nothing is kept; the session is stopped either way. A
    /// session of another machine type than the file's throws
    /// MachineTypeMismatch, and the file is left as it was.
    @MainActor
    public func saveAndStop(_ session: EmulatorSession, tracker: ResetTracker) async throws {
        guard session.kind == kind else {
            await session.stop()
            throw MachineTypeMismatch(expected: kind, found: session.kind)
        }
        remove()
        do {
            try FileManager.default.createDirectory(at: url.deletingLastPathComponent(),
                                                    withIntermediateDirectories: true)
            session.pause()
            let partial = partialURL
            let images = try await session.perform { core in
                let images = try core.imagesInUse()
                try core.saveState(to: partial)
                return images
            }
            await session.stop()
            var records: [ImageRecord] = []
            for image in images {
                guard let record = ImageRecord(image) else { throw CocoaError(.fileNoSuchFile) }
                records.append(record)
            }
            let record = Record(version: Record.currentVersion, mode: kind == .pc9821 ? nil : kind.rawValue,
                                tracker: tracker, images: records)
            try JSONEncoder().encode(record).write(to: recordURL, options: .atomic)
            try FileManager.default.moveItem(at: partial, to: url)
        } catch {
            await session.stop()
            remove()
            throw error
        }
    }

    /// What loading the kept state did.
    public enum Outcome: Equatable, Sendable {
        /// No state was kept.
        case none
        /// The machine runs from the state; the tracker says what waited
        /// for a reset at the quit.
        case resumed(ResetTracker)
        /// The state could not be used (saved by another build, damaged,
        /// or without its record): it was removed and the machine starts
        /// afresh (reset if the core had read part of the state).
        case discarded
        /// The images the state uses are not the ones at the quit (changed,
        /// gone, or other images in the drives): the state was removed
        /// without being loaded.
        case imagesChanged([ImageChange])
        /// The file is of another machine type than the session (the
        /// session is not of the file's machine type, or the record or the
        /// state names another one): nothing was loaded, and the file was
        /// left as it is. The machine runs as it started.
        case otherMachineType
    }

    /// Checks the images, then loads the kept state into session's machine,
    /// and removes the state. Never throws: a state that cannot be used is
    /// dropped. The machine must not have run since the session started
    /// (start it paused): a frame could write to a disk the state uses.
    /// A file of another machine type than the session's is refused
    /// (.otherMachineType) before anything is checked or loaded, and left
    /// as it is.
    @MainActor
    public func load(into session: EmulatorSession) async -> Outcome {
        guard session.kind == kind else { return .otherMachineType }
        guard exists else {
            remove()
            return .none
        }
        let record = (try? Data(contentsOf: recordURL)).flatMap { try? JSONDecoder().decode(Record.self, from: $0) }
        // Only positive evidence of another machine type refuses: a record
        // that names one, or a state of the other core.
        if let record, record.version == Record.currentVersion, record.machineType != kind {
            return .otherMachineType
        }
        if let found = EmulatorCore.machineType(ofStateAt: url), found != kind {
            return .otherMachineType
        }
        defer { remove() }
        guard let record, record.version == Record.currentVersion else {
            // Without its record (a state of an earlier NP2A, a damaged
            // file) the images cannot be checked.
            return .discarded
        }
        let wasRunning = session.runState == .running
        session.pause()
        defer {
            if wasRunning { session.resume() }
        }
        let current: [EmulatorCore.ImageInUse]
        do {
            current = try await session.perform { core in
                // What the machine wrote since the start is in the files.
                try core.flushImages()
                return try core.imagesInUse()
            }
        } catch {
            return .discarded
        }
        let changes = Self.changes(recorded: record.images, current: current)
        guard changes.isEmpty else {
            return .imagesChanged(changes)
        }
        do {
            try await session.loadState(from: url)
        } catch {
            // The core may have read part of it (statsave_load stops at the
            // first bad record): start the machine afresh.
            try? await session.reset()
            return .discarded
        }
        return .resumed(record.tracker)
    }

    /// The differences between the images a state uses and the machine's
    /// now: every image the state uses must be in the same drive, at the
    /// same path, unchanged, and no drive may hold an image it did not.
    static func changes(recorded: [ImageRecord], current: [EmulatorCore.ImageInUse]) -> [ImageChange] {
        var changes: [ImageChange] = []
        for image in recorded {
            let slot = ImageSlot(unit: image.unit, kind: image.kind)
            guard let now = ImageRecord(EmulatorCore.ImageInUse(unit: image.unit, kind: image.kind,
                                                                path: image.path)) else {
                changes.append(ImageChange(slot: slot, path: image.path, kind: .missing))
                continue
            }
            if !image.isUnchanged(now) {
                changes.append(ImageChange(slot: slot, path: image.path, kind: .modified))
            } else if !current.contains(where: { $0.unit == image.unit && $0.path == image.path }) {
                changes.append(ImageChange(slot: slot, path: image.path, kind: .removed))
            }
        }
        for image in current where !recorded.contains(where: { $0.unit == image.unit && $0.path == image.path }) {
            changes.append(ImageChange(slot: ImageSlot(unit: image.unit, kind: image.kind), path: image.path,
                                       kind: .added))
        }
        return changes
    }

    /// Removes the kept state and its record.
    public func remove() {
        try? FileManager.default.removeItem(at: url)
        try? FileManager.default.removeItem(at: recordURL)
        try? FileManager.default.removeItem(at: partialURL)
    }
}
