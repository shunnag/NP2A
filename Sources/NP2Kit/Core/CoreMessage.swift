//
// CoreMessage.swift: the messages of the emulator core, by what they are
// about, so that the app can explain each in its own words.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// A message of the core (EmulatorMessage) by what it is about. The core's
/// texts are terse English ("IDE#0 file open error"); the app shows its own
/// localised text for each kind and keeps the core's text only for kinds it
/// does not know.
///
/// The messages that can reach the app (Docs/port-contract.txt lists the
/// upstream callers of np2a_port_msgbox; the facade posts the rest):
/// - fdd/diskdrv.c, diskdrv_hddbind(), at every reset: "HD image file open
///   error" with "IDE#n file open error", "IDE#n file already opened",
///   "SCSI#n file open error" or "SCSI#n file already opened" (SASI#n in
///   builds without IDE, SCSI#0-3 after patch 0004).
/// - fdd/diskdrv.c, a failed floppy insertion: "FD image file open error"
///   and the drive name (FDD1 through FDD4).
/// - cbus/ideio.c, an IDE command the controller does not know: "ide_panic"
///   with "ideio: unknown command xx"; upstream then calls exit(), which in
///   NP2A resets the machine (see below).
/// - i386c/ia32/ia32.c, at reset: "Error" with "Cannot allocate extended
///   memory." (the machine runs without extended memory).
/// - i386c/ia32/interface.c: "ia32_panic" (a message and the CPU registers;
///   the core resets the machine), "ia32_warning", "ia32_printf".
/// - np2a_misc.c, taskmng_exit(): "NP2A" with "The guest requested to quit
///   the emulator." (info).
/// - np2a_facade.c, np2a_state_load(): "State load" with the fmgen or Sound
///   Blaster 16 text (error; the machine was reset).
/// - np2a_facade.c, after an exit() of upstream code (compiler.h): "Machine
///   reset" with "exit(1) at ideio.c:390", info after the upstream code's
///   own message (ide_panic), else error.
public enum CoreMessage: Equatable, Sendable {
    /// The image configured for a slot could not be opened at a reset; the
    /// machine runs without it. inUse: the file is locked (another program
    /// has it open).
    case hardDiskNotOpened(DiskSlot, inUse: Bool)
    /// A delayed insertion ended without a readable disk (drive 0...3).
    case floppyNotOpened(Int)
    /// A CD-ROM image disappeared during the disc-change delay.
    case cdNotOpened
    /// The emulated IDE controller got a command it does not know.
    case ideControllerFailed(detail: String)
    /// No memory for the configured extended memory.
    case extendedMemoryUnavailable
    /// The emulated CPU stopped on an error (the core reset the machine);
    /// detail: the core's text and the registers.
    case cpuFailed(detail: String)
    case cpuWarning(detail: String)
    /// Text the CPU core prints (diagnostics).
    case cpuOutput(detail: String)
    /// The guest asked the emulator to quit.
    case guestQuit
    /// The loader found fmgen data after validation and had to reset the machine.
    case stateNeedsFMGen
    /// A state with a Sound Blaster 16 board, which this build lacks.
    case stateNeedsSoundBlaster16
    /// Upstream code gave up (exit()), and the core reset the machine;
    /// detail: "exit(1) at ideio.c:390". explained: the message before it
    /// (such as ideControllerFailed) said what happened.
    case machineReset(detail: String, explained: Bool)
    case other(title: String, text: String)

    public init(_ message: EmulatorMessage) {
        let text = message.text.trimmingCharacters(in: .whitespacesAndNewlines)
        switch message.title {
        case "FD image file open error":
            if let drive = ["FDD1", "FDD2", "FDD3", "FDD4"].firstIndex(of: text) {
                self = .floppyNotOpened(drive)
            } else {
                self = .other(title: message.title, text: message.text)
            }
        case "CD image file open error":
            self = .cdNotOpened
        case "HD image file open error":
            self = Self.hardDisk(text) ?? .other(title: message.title, text: message.text)
        case "ide_panic":
            self = .ideControllerFailed(detail: text)
        case "Error" where text == "Cannot allocate extended memory.":
            self = .extendedMemoryUnavailable
        case "ia32_panic":
            self = .cpuFailed(detail: text)
        case "ia32_warning":
            self = .cpuWarning(detail: text)
        case "ia32_printf":
            self = .cpuOutput(detail: text)
        case "NP2A" where text == "The guest requested to quit the emulator.":
            self = .guestQuit
        case "State load" where text.hasPrefix("The state was saved with fmgen"):
            self = .stateNeedsFMGen
        case "State load" where text.hasPrefix("The state was saved with a Sound Blaster 16 board"):
            self = .stateNeedsSoundBlaster16
        case "Machine reset":
            self = .machineReset(detail: text, explained: message.level == .info)
        default:
            self = .other(title: message.title, text: message.text)
        }
    }

    /// "IDE#0 file open error", "SCSI#2 file already opened", "SASI#1 ...".
    private static func hardDisk(_ text: String) -> CoreMessage? {
        let parts = text.split(separator: " ", maxSplits: 1).map(String.init)
        guard parts.count == 2, let hash = parts[0].firstIndex(of: "#"),
              let unit = Int(parts[0][parts[0].index(after: hash)...]), (0...3).contains(unit) else { return nil }
        let inUse: Bool
        switch parts[1] {
        case "file open error": inUse = false
        case "file already opened": inUse = true
        default: return nil
        }
        switch parts[0][..<hash] {
        case "IDE", "SASI": return .hardDiskNotOpened(.ide(unit), inUse: inUse)
        case "SCSI": return .hardDiskNotOpened(.scsi(unit), inUse: inUse)
        default: return nil
        }
    }
}
