//
// StateSaveSoundTests.swift: a state save leaves the sound alone, a load
// resumes it.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    /// A state save leaves the running machine's sound exactly as it was (a
    /// save used to silence every sound source until the next reset or
    /// load), and a load resumes the state's sound at once.
    @MainActor
    @Suite struct StateSaveSoundTests {
        typealias Capture = AudioRateTests.Capture

        /// A test tone, the sound board it plays on and its frequency.
        struct Source: Sendable, CustomStringConvertible {
            var name: String
            /// SNDboard; nil for the default board (the PC-9801-86).
            var board: UInt8?
            var toneDivisor: UInt16?
            var writes: [TestDisks.OPNAWrite] = []
            var ports: (address: UInt16, data: UInt16) = (0x188, 0x18a)
            var hz: Double
            var description: String { name }

            init(name: String, board: UInt8? = nil, toneDivisor: UInt16? = nil, writes: [TestDisks.OPNAWrite] = [],
                 ports: (address: UInt16, data: UInt16) = (0x188, 0x18a), hz: Double) {
                self.name = name
                self.board = board
                self.toneDivisor = toneDivisor
                self.writes = writes
                self.ports = ports
                self.hz = hz
            }

            init(_ tone: AudioRateTests.Tone) {
                self.init(name: tone.name, toneDivisor: tone.toneDivisor, writes: tone.opnaWrites, hz: tone.hz)
            }

            func writeFloppy(in base: URL) throws -> URL {
                let url = base.appending(path: "\(name).hdm")
                try TestDisks.writeBootFloppy(to: url, toneDivisor: toneDivisor, opnaWrites: writes, registerPorts: ports)
                return url
            }

            /// Channel 1 of the PC-9801-118's OPL3 (OPL2 mode) as a sine:
            /// the modulator at the lowest level, the carrier at full level
            /// with a sustained envelope, at F-number 655 and block 5 (999.5 Hz
            /// at the 14.4 MHz clock the core gives the chip).
            static let opl3 = Source(name: "OPL3", board: 0x08, writes: [
                .init(0x20, 0x01), .init(0x23, 0x21),   // multiple 1; carrier sustained
                .init(0x40, 0x3f), .init(0x43, 0x00),   // modulator lowest level, carrier full level
                .init(0x60, 0xf0), .init(0x63, 0xf0),   // attack rate 15, decay rate 0
                .init(0x80, 0x0f), .init(0x83, 0x0f),   // sustain level 0, release rate 15
                .init(0xe0, 0x00), .init(0xe3, 0x00),   // sine
                .init(0xc0, 0x30),                      // left and right, FM, feedback 0
                .init(0xa0, 0x8f), .init(0xb0, 0x36),   // F-number 655, block 5, key on
            ], ports: (0x1488, 0x1489), hz: 655 * 14_400_000 / 288 / 32_768)

            static let all = AudioRateTests.Tone.all.map(Source.init) + [opl3]
        }

        nonisolated static let rates: [UInt32] = [44_100, 48_000]
        /// Both rates in the PC-9821 machine; the PC-9801 machine (the same
        /// sound code, built for the i286 core) at one.
        nonisolated static let cases: [(UInt32, CoreKind)] = rates.map { ($0, CoreKind.pc9821) } + [(44_100, .pc9801)]
        /// Video frames per measurement.
        static let window = 30

        /// fmgen off, and on in builds that have it (the FM and SSG tones then
        /// come from fmgen instead of the core's own generators).
        static var fmgenChoices: [Bool] {
            EmulatorCore.hasFeature(.fmgen, kind: .pc9821) ? [false, true] : [false]
        }

        /// Largest absolute sample of a capture after its first two video
        /// frames, both channels.
        static func peak(_ capture: Capture) -> Int {
            guard capture.pulled.count > 2 else { return 0 }
            return capture.samples[(capture.pulled[1] * 2)...].map { abs(Int($0)) }.max() ?? 0
        }

        /// Stereo frames before the first sound in a capture.
        static func leadingSilence(_ capture: Capture) -> Int {
            (capture.samples.firstIndex { $0 != 0 } ?? capture.samples.count) / 2
        }

        /// Whether peak is within 5 % of reference: neither silence nor a
        /// stream mixed in twice.
        static func same(_ peak: Int, as reference: Int) -> Bool {
            abs(peak - reference) * 20 <= reference
        }

        static func hz(_ value: Double?) -> String {
            value.map { String(format: "%.2f Hz", $0) } ?? "silence"
        }

        static func measure(_ core: EmulatorCore) -> Capture {
            AudioRateTests.capture(core, frames: window)
        }

        /// The index of the first sample in which two captures differ, nil
        /// when they are the same.
        static func firstDifference(_ a: Capture, _ b: Capture) -> Int? {
            if let index = zip(a.samples, b.samples).enumerated().first(where: { $0.element.0 != $0.element.1 })?.offset {
                return index
            }
            return a.samples.count == b.samples.count ? nil : min(a.samples.count, b.samples.count)
        }

        /// A core at rate with fmgen as given and the source's sound board.
        static func core(for source: Source, base: URL, rate: UInt32, fmgen: Bool, kind: CoreKind) throws -> EmulatorCore {
            let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: rate), kind: kind)
            if EmulatorCore.hasFeature(.fmgen, kind: kind) {
                try core.setSetting("USEFMGEN", to: fmgen ? "true" : "false")
            }
            if let board = source.board {
                try core.setSetting("SNDboard", to: String(board, radix: 16))
            }
            core.reset()
            return core
        }

        /// Such a core with the source's floppy in drive 1, run until the
        /// tone plays.
        static func toneCore(_ source: Source, base: URL, rate: UInt32, fmgen: Bool, kind: CoreKind) throws -> EmulatorCore {
            let floppy = try source.writeFloppy(in: base)
            let core = try core(for: source, base: base, rate: rate, fmgen: fmgen, kind: kind)
            try core.insertFloppy(drive: 0, url: floppy)
            AudioRateTests.drain()
            _ = AudioRateTests.capture(core, frames: AudioRateTests.toneFrom)
            return core
        }

        /// The user's case: saves on the running machine (one, three in a
        /// row, and one that fails) leave its sound bit for bit as the same
        /// run without them. Both runs start from one state loaded into the
        /// same core: two new cores in one test process can start fmgen's
        /// SSG in different phases (state that a core leaves behind).
        @Test(arguments: cases)
        func savesLeaveTheSoundAsItWas(rate: UInt32, kind: CoreKind) throws {
            for fmgen in Self.fmgenChoices {
                for source in Source.all {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let context = "\(source) at \(rate) Hz, fmgen \(fmgen ? "on" : "off"), \(kind)"
                    let core = try Self.toneCore(source, base: base, rate: rate, fmgen: fmgen, kind: kind)
                    let start = base.appending(path: "start.np2s")
                    try core.saveState(to: start)
                    func run(saving: Bool) throws -> Capture {
                        try core.loadState(from: start)
                        var capture = Capture(rate: core.audioSampleRate)
                        func record() {
                            let part = AudioRateTests.capture(core, frames: 20)
                            let offset = capture.pulled.last ?? 0
                            capture.samples += part.samples
                            capture.pulled += part.pulled.map { $0 + offset }
                        }
                        record()
                        if saving {
                            try core.saveState(to: base.appending(path: "once.np2s"))
                        }
                        record()
                        if saving {
                            for i in 1...3 {
                                try core.saveState(to: base.appending(path: "row\(i).np2s"))
                            }
                        }
                        record()
                        if saving {
                            #expect(throws: EmulatorError.io) {
                                try core.saveState(to: base.appending(path: "no-such-directory/failed.np2s"))
                            }
                        }
                        record()
                        return capture
                    }
                    let plain = try run(saving: false)
                    let saved = try run(saving: true)
                    #expect(Self.peak(plain) > 0, "\(context): silent")
                    #expect(saved.pulled == plain.pulled, "\(context)")
                    let first = Self.firstDifference(saved, plain)
                    #expect(first == nil,
                            "\(context): sample \(first ?? 0) of \(plain.samples.count) differs: \(first.map { saved.samples[$0] } ?? 0) with the saves, \(first.map { plain.samples[$0] } ?? 0) without")
                }
            }
        }

        /// A load resumes the state's sound within a few samples (the stream
        /// starts afresh at the state's clock, with no silent stretch), at
        /// the level and pitch it had.
        @Test(arguments: cases)
        func loadResumesTheSound(rate: UInt32, kind: CoreKind) throws {
            for fmgen in Self.fmgenChoices {
                for source in Source.all {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let context = "\(source) at \(rate) Hz, fmgen \(fmgen ? "on" : "off"), \(kind)"
                    let core = try Self.toneCore(source, base: base, rate: rate, fmgen: fmgen, kind: kind)
                    let before = Self.measure(core)
                    let state = base.appending(path: "tone.np2s")
                    try core.saveState(to: state)
                    // Run on, so that the machine the state replaces is at
                    // another clock.
                    _ = AudioRateTests.capture(core, frames: 60)
                    try core.loadState(from: state)
                    let after = Self.measure(core)
                    #expect(Self.leadingSilence(after) < 32, "\(context): \(Self.leadingSilence(after)) silent frames after the load")
                    if source.board == 0x08 {
                        // Upstream: the PC-9801-118's OPL3 writes go to two
                        // generators, the YMF262 emulation and the core's
                        // OPL generator, which opl3_bind() binds for the key
                        // display (ym_o1489() and sb16_o21d2() in
                        // cbus/board118.c, writeRegister() in sound/opl3.c).
                        // A load restores the first's state but resets the
                        // second, so the two waves add up in another phase:
                        // the level changes, the pitch does not.
                        withKnownIssue("the PC-9801-118's OPL3 level after a load") {
                            #expect(Self.same(Self.peak(after), as: Self.peak(before)),
                                    "\(context): peak \(Self.peak(after)) after the load, \(Self.peak(before)) before the save")
                        }
                        #expect(Self.peak(after) > 0, "\(context): silent after the load")
                    } else {
                        #expect(Self.same(Self.peak(after), as: Self.peak(before)),
                                "\(context): peak \(Self.peak(after)) after the load, \(Self.peak(before)) before the save")
                    }
                    let hzBefore = before.frequency(from: 2, to: Self.window - 1)
                    let hzAfter = after.frequency(from: 2, to: Self.window - 1)
                    #expect(hzBefore.map { abs($0 / source.hz - 1) < 0.01 } == true && hzAfter.map { abs($0 / source.hz - 1) < 0.01 } == true,
                            "\(context): \(Self.hz(hzBefore)) before the save, \(Self.hz(hzAfter)) after the load, expected \(Self.hz(source.hz))")
                }
            }
        }

        /// A load gives the same samples in the core that saved the state,
        /// after it ran on, as in a new core (as at a launch that resumes
        /// the machine): both start the stream afresh from the state.
        @Test(arguments: cases)
        func loadIntoNewCoreMatchesLoadIntoSameCore(rate: UInt32, kind: CoreKind) throws {
            for fmgen in Self.fmgenChoices {
                for source in Source.all {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let context = "\(source) at \(rate) Hz, fmgen \(fmgen ? "on" : "off"), \(kind)"
                    let state = base.appending(path: "tone.np2s")
                    let sameCore: Capture
                    do {
                        let core = try Self.toneCore(source, base: base, rate: rate, fmgen: fmgen, kind: kind)
                        try core.saveState(to: state)
                        _ = AudioRateTests.capture(core, frames: 60)
                        try core.loadState(from: state)
                        sameCore = AudioRateTests.capture(core, frames: 60)
                    }
                    let core = try Self.core(for: source, base: base, rate: rate, fmgen: fmgen, kind: kind)
                    AudioRateTests.drain()
                    try core.loadState(from: state)
                    let newCore = AudioRateTests.capture(core, frames: 60)
                    #expect(Self.peak(sameCore) > 0, "\(context): silent after the load")
                    #expect(sameCore.pulled == newCore.pulled, "\(context)")
                    let first = Self.firstDifference(sameCore, newCore)
                    #expect(first == nil,
                            "\(context): sample \(first ?? 0) of \(sameCore.samples.count) differs: \(first.map { sameCore.samples[$0] } ?? 0) in the same core, \(first.map { newCore.samples[$0] } ?? 0) in a new one")
                }
            }
        }

        /// Every sound board: the beeper, which is bound after the board's
        /// own sources, sounds as before after saves, and resumes at once
        /// after a load (which binds every source twice).
        @Test(arguments: CoreKind.allCases) func everyBoardSoundsAfterSavesAndLoad(kind: CoreKind) throws {
            for fmgen in Self.fmgenChoices {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let floppy = try Source(AudioRateTests.Tone.beeper).writeFloppy(in: base)
                let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: 44_100), kind: kind)
                if EmulatorCore.hasFeature(.fmgen, kind: kind) {
                    try core.setSetting("USEFMGEN", to: fmgen ? "true" : "false")
                }
                let hz = AudioRateTests.Tone.beeper.hz
                for board in CoreCatalog(kind).soundBoards {
                    try core.setSetting("SNDboard", to: String(board.id, radix: 16))
                    core.reset()
                    try core.insertFloppy(drive: 0, url: floppy)
                    AudioRateTests.drain()
                    _ = AudioRateTests.capture(core, frames: AudioRateTests.toneFrom)
                    let before = Self.measure(core)
                    let state = base.appending(path: "board.np2s")
                    for _ in 1...3 {
                        try core.saveState(to: state)
                    }
                    let afterSaves = Self.measure(core)
                    try core.loadState(from: state)
                    let afterLoad = Self.measure(core)
                    let context = "board \(String(format: "%02X", board.id)) \(board.name), fmgen \(fmgen ? "on" : "off"), \(kind)"
                    // Without fmgen, the five OPNAs and the PCM of PX2 (with
                    // the IDE CD-DA stream) fill the core's table of 16
                    // streams (STREAM_CBMAX, sound/sound.c), so the beeper,
                    // registered last, is left out at every reset and load.
                    if board.id == 0x50 && !fmgen {
                        continue
                    }
                    #expect(Self.peak(before) > 0, "\(context): silent before the saves")
                    for (step, capture) in [("the saves", afterSaves), ("the load", afterLoad)] {
                        #expect(Self.same(Self.peak(capture), as: Self.peak(before)),
                                "\(context): peak \(Self.peak(capture)) after \(step), \(Self.peak(before)) before")
                        let measured = capture.frequency(from: 2, to: Self.window - 1)
                        #expect(measured.map { abs($0 / hz - 1) < 0.01 } == true, "\(context): \(Self.hz(measured)) after \(step)")
                    }
                    #expect(Self.leadingSilence(afterLoad) < 32, "\(context): \(Self.leadingSilence(afterLoad)) silent frames after the load")
                }
            }
        }

    }
}
