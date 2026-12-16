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
    /// Hard disk extensions: T98 THD, T98-Next NHD and VHD, Anex86 HDI,
    /// SASI/SCSI raw images.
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
}
