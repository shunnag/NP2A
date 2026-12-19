//
// CoreMessageTests.swift: the core's messages sorted by what they are about.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Testing
@testable import NP2Kit

struct CoreMessageTests {
    private func message(_ title: String, _ text: String, _ level: EmulatorMessage.Level = .warning) -> CoreMessage {
        CoreMessage(EmulatorMessage(level: level, title: title, text: text))
    }

    /// The texts as upstream writes them (fdd/diskdrv.c and the others
    /// CoreMessage lists).
    @Test func knownMessages() {
        #expect(message("FD image file open error", "FDD1") == .floppyNotOpened(0))
        #expect(message("FD image file open error", "FDD4") == .floppyNotOpened(3))
        #expect(message("CD image file open error", "CD-ROM") == .cdNotOpened)
        let hd = "HD image file open error"
        #expect(message(hd, "IDE#0 file open error") == .hardDiskNotOpened(.ide(0), inUse: false))
        #expect(message(hd, "IDE#3 file already opened") == .hardDiskNotOpened(.ide(3), inUse: true))
        #expect(message(hd, "SASI#1 file open error") == .hardDiskNotOpened(.ide(1), inUse: false))
        #expect(message(hd, "SCSI#2 file open error") == .hardDiskNotOpened(.scsi(2), inUse: false))
        #expect(message(hd, "SCSI#0 file already opened") == .hardDiskNotOpened(.scsi(0), inUse: true))
        #expect(message("ide_panic", "ideio: unknown command 5a") == .ideControllerFailed(detail: "ideio: unknown command 5a"))
        #expect(message("Error", "Cannot allocate extended memory.") == .extendedMemoryUnavailable)
        #expect(message("ia32_panic", "exec_1step: x\nEAX=0\n") == .cpuFailed(detail: "exec_1step: x\nEAX=0"))
        #expect(message("ia32_warning", "w\n") == .cpuWarning(detail: "w"))
        #expect(message("ia32_printf", "p\n") == .cpuOutput(detail: "p"))
        #expect(message("NP2A", "The guest requested to quit the emulator.", .info) == .guestQuit)
        #expect(message("State load", "The state was saved with fmgen, which this build does not include. The machine was reset.",
                        .error) == .stateNeedsFMGen)
        #expect(message("State load", "The state was saved with a Sound Blaster 16 board, which this build does not include. The machine was reset.",
                        .error) == .stateNeedsSoundBlaster16)
        #expect(message("Machine reset", "exit(1) at ideio.c:390", .info)
                == .machineReset(detail: "exit(1) at ideio.c:390", explained: true))
        #expect(message("Machine reset", "exit(1) at x.c:1", .error) == .machineReset(detail: "exit(1) at x.c:1", explained: false))
    }

    /// Anything else keeps the core's own title and text.
    @Test func unknownMessages() {
        #expect(message("FD image file open error", "FDD5") == .other(title: "FD image file open error", text: "FDD5"))
        let hd = "HD image file open error"
        for text in ["IDE#5 file open error", "IDE# file open error", "CD#0 file open error", "IDE#0 is broken"] {
            #expect(message(hd, text) == .other(title: hd, text: text))
        }
        #expect(message("Error", "Something else.") == .other(title: "Error", text: "Something else."))
        #expect(message("", "") == .other(title: "", text: ""))
    }
}
