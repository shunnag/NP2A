//
// DiskImageKind.swift: kinds of disk images by file name extension.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// What a disk image file is, judged by its extension (as the core does).
public enum DiskImageKind: String, CaseIterable, Sendable, Codable {
    case floppy
    case hardDisk
    case cdrom

    /// Floppy extensions the core recognises: D88 family, FDI, DCP/DCU,
    /// NFD, VFDD and raw ("BETA") images.
    public static let floppyExtensions: [String] = [
        "d88", "88d", "d98", "98d", "fdi", "dcp", "dcu", "nfd", "vfdd",
        "xdf", "hdm", "dup", "2hd", "tfd", "fim", "img", "ima", "flp", "fdd", "hd4", "hd5", "hd9", "h01", "hdb", "ddb", "dd6", "dd9", "dsk",
    ]
    /// Hard disk extensions: T98 THD, T98-Next NHD, Virtual98 HDD,
    /// Virtual PC VHD, Anex86 HDI and SASI/SCSI images.
    public static let hardDiskExtensions: [String] = ["thd", "nhd", "hdi", "hdd", "hdn", "hds", "slh", "vhd"]
    /// CD-ROM extensions: cue sheets, CloneCD, MDS, Nero and ISO.
    public static let cdromExtensions: [String] = ["cue", "ccd", "cdm", "mds", "nrg", "iso"]

    public var fileExtensions: [String] {
        switch self {
        case .floppy: Self.floppyExtensions
        case .hardDisk: Self.hardDiskExtensions
        case .cdrom: Self.cdromExtensions
        }
    }

    /// Kind of the file at url, or nil for an unknown extension.
    public static func detect(_ url: URL) -> DiskImageKind? {
        detect(fileExtension: url.pathExtension)
    }

    public static func detect(fileExtension: String) -> DiskImageKind? {
        let ext = fileExtension.lowercased()
        for kind in allCases where kind.fileExtensions.contains(ext) {
            return kind
        }
        return nil
    }

    /// A bookmark can return /private/var for an image selected in /var.
    /// Keep the original spelling in states and settings.
    static func samePath(_ a: String, _ b: String) -> Bool {
        a == b || URL(fileURLWithPath: a).standardizedFileURL.path == URL(fileURLWithPath: b).standardizedFileURL.path
    }
}

extension DiskSlot {
    /// Prefer menu order. If a later image needs a particular bus, move
    /// the last compatible image to a free slot on the other bus. With
    /// only IDE/SASI and SCSI this fits every batch that can fit, without
    /// dropping an earlier image to make room.
    public static func assign(_ images: [URL], to slots: [DiskSlot]) -> [DiskSlot?] {
        var available = slots
        var result = [DiskSlot?](repeating: nil, count: images.count)
        var placed: [Int] = []
        for (index, image) in images.enumerated() {
            if available.isEmpty { break }
            let ext = image.pathExtension
            if let i = available.firstIndex(where: { $0.acceptsHardDisk(fileExtension: ext) }) {
                result[index] = available.remove(at: i)
            } else {
                for earlier in placed.reversed() {
                    guard let slot = result[earlier], slot.acceptsHardDisk(fileExtension: ext),
                          let i = available.firstIndex(where: { $0.acceptsHardDisk(fileExtension: images[earlier].pathExtension) })
                    else { continue }
                    result[earlier] = available.remove(at: i)
                    result[index] = slot
                    break
                }
            }
            if result[index] != nil { placed.append(index) }
        }
        return result
    }

    /// The combinations sxsihdd_open accepts. An IDE unit and a SASI
    /// unit have the same interface number in the core.
    public func acceptsHardDisk(fileExtension ext: String) -> Bool {
        switch (self, ext.lowercased()) {
        case (_, "nhd"), (_, "hdi"), (_, "vhd"),
             (.ide, "thd"), (.ide, "slh"),
             (.scsi, "hdd"), (.scsi, "hdn"), (.scsi, "hds"):
            true
        default:
            false
        }
    }
}
