// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @MainActor
    @Suite struct YMFMTests {
        typealias Sound = StateSaveSoundTests
        typealias Tone = AudioRateTests.Tone

        /// A minimal boot sector for address-only writes and two simultaneous
        /// boards. An instruction pair followed by OUT for each port cycle.
        private static func boot(_ base: URL, _ source: Sound.Source, _ kind: CoreKind,
                                 writes: [(UInt16, UInt8)], fmgen: Bool = false) throws -> EmulatorCore {
            var code: [UInt8] = [0xfa] // cli
            for (port, byte) in writes {
                code += [0xba, UInt8(truncatingIfNeeded: port), UInt8(port >> 8), 0xb0, byte, 0xee]
            }
            code += [0xfb, 0xf4, 0xeb, 0xfd] // sti, hlt, jmp hlt
            try #require(code.count <= 1024)
            var disk = Data(count: TestDisks.raw2HDSize)
            disk.replaceSubrange(0..<code.count, with: code)
            let url = base.appending(path: "ports.hdm")
            try disk.write(to: url)
            let core = try Sound.core(for: source, base: base, rate: 44_100, fmgen: fmgen, kind: kind)
            try core.insertFloppy(drive: 0, url: url)
            AudioRateTests.drain()
            _ = AudioRateTests.capture(core, frames: AudioRateTests.toneFrom)
            return core
        }

        private static func ports(_ tone: Tone, at address: UInt16) -> [(UInt16, UInt8)] {
            tone.opnaWrites.flatMap { [(address, $0.register), (address + 2, $0.value)] }
        }

        @Test(arguments: CoreKind.allCases)
        func addressOnlyPrescaler(kind: CoreKind) throws {
            for board: UInt8 in [0x02, 0x04, 0x20, 0x08, 0x70] {
                for (tone, selector, gain): (Tone, UInt8, Double) in [(.fm, 0x2e, 2), (.ssg, 0x2f, 4)] {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    // The YMF288 on the 118 and WaveStar is fixed-clock.
                    let expected = tone.hz * ([0x08, 0x70].contains(board) ? 1 : gain)
                    let source = Sound.Source(name: tone.name, board: board, hz: expected)
                    let writes = Self.ports(tone, at: 0x188) + [(0x188, selector)]
                    let core = try Self.boot(base, source, kind, writes: writes)
                    let state = base.appending(path: "divided.np2s")
                    let before = Sound.measure(core)
                    try core.saveState(to: state)
                    core.reset()
                    try core.loadState(from: state)
                    for capture in [before, Sound.measure(core)] {
                        let hz = Sound.frequency(capture) ?? 0
                        #expect(abs(hz / expected - 1) < 0.01, "\(kind) \(board) \(tone), \(hz) vs \(expected)")
                    }
                }
            }
        }

        @Test(arguments: CoreKind.allCases)
        func simultaneousOPNBoards(kind: CoreKind) throws {
            let speak = Sound.Source(name: "86 + Speak", board: 0x24, settings: [("optSPBRD", "c1")], hz: Tone.fm.hz)
            let pair = Sound.Source(name: "86 + 118", board: 0x68, settings: [("opt118io", "0288")], hz: Tone.fm.hz * 2)
            for (source, second, ssgRMS): (Sound.Source, UInt16, Double) in [(speak, 0x088, 2430), (pair, 0x288, 2030)] {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                var writes = Self.ports(.fm, at: 0x188) + Self.ports(.ssg, at: second)
                if second == 0x288 {
                    // Only the 86 may change its prescaler. The second port belongs to the 118.
                    writes += [(0x188, 0x2e), (second, 0x2f)]
                }
                let core = try Self.boot(base, source, kind, writes: writes)
                let state = base.appending(path: "two-boards.np2s")
                try core.saveState(to: state)
                for resume in [false, true] {
                    if resume {
                        core.reset()
                        try core.loadState(from: state)
                    }
                    for fm in [false, true] {
                        try core.setSetting("volume_F", to: fm ? "64" : "0")
                        try core.setSetting("volume_S", to: fm ? "0" : "64")
                        _ = AudioRateTests.capture(core, frames: 8)
                        let capture = Sound.measure(core)
                        let hz = Sound.frequency(capture) ?? 0
                        let expected = fm ? source.hz : Tone.ssg.hz
                        #expect(abs(hz / expected - 1) < 0.01, "\(kind), \(source.name), \(resume), \(fm), \(hz) vs \(expected)")
                        let rms = sqrt(capture.samples.reduce(0.0) { $0 + Double($1) * Double($1) }
                                       / Double(capture.samples.count))
                        #expect(abs(rms - (fm ? 5777 : ssgRMS)) < 45, "\(kind), \(source.name), \(resume), \(fm), \(rms)")
                    }
                }
            }
        }

        /// Isolate the two signals with the live controls after programming
        /// the real I/O ports from the same boot sector.
        @Test(arguments: CoreKind.allCases)
        func mixerAndWiring(kind: CoreKind) throws {
            for board: UInt8 in [0x02, 0x04, 0x08, 0x20, 0x22, 0x83, 0x24, 0x70] {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let source = Sound.Source(name: "mixer", board: board,
                                          writes: Tone.fm.opnaWrites + Tone.ssg.opnaWrites, hz: Tone.fm.hz)
                let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: false, kind: kind)
                let info = "\(kind), board \(String(board, radix: 16))"
                func levels(_ fm: Int, _ ssg: Int) throws -> [Double] {
                    try core.setSetting("volume_F", to: String(fm))
                    try core.setSetting("volume_S", to: String(ssg))
                    _ = AudioRateTests.capture(core, frames: 8)
                    let samples = Sound.measure(core).samples
                    try #require(!samples.isEmpty)
                    var energy = [0.0, 0.0]
                    for (i, sample) in samples.enumerated() {
                        energy[i & 1] += Double(sample) * Double(sample)
                    }
                    return energy.map { sqrt(2 * $0 / Double(samples.count)) }
                }
                let fm = try levels(64, 0)
                let ssg = try levels(0, 64)
                let high = try levels(128, 0)
                let silence = try levels(0, 0)
                #expect(silence == [0, 0], "\(info)")
                for side in 0...1 {
                    let fmExpected = board == 0x22 ? side == 0 : board == 0x83 ? side == 1 : true
                    let ssgExpected = board == 0x22 ? side == 1 : board == 0x83 ? side == 0 : true
                    let expectedSSG = [0x02, 0x20, 0x22, 0x83].contains(board) ? 2430.0 : 2030.0
                    #expect(abs(fm[side] - (fmExpected ? 5777 : 0)) < 40, "\(info) FM \(fm)")
                    #expect(abs(ssg[side] - (ssgExpected ? expectedSSG : 0)) < 45, "\(info) SSG \(ssg)")
                    #expect(abs(high[side] - 2 * fm[side]) < 60, "\(info) FM \(high)")
                }
                _ = try levels(64, 64)
                let state = base.appending(path: "both.np2s")
                try core.saveState(to: state)
                core.reset()
                try core.loadState(from: state)
                let resumed = try levels(64, 0)
                for side in 0...1 {
                    #expect(abs(resumed[side] - fm[side]) < 40, "\(info) after load \(resumed)")
                }
            }
        }

        /// On the two split-output YM2203 cards, the SSG never enters the
        /// FM jack. The guest attempts to pan the FM signal to both sides.
        @Test(arguments: CoreKind.allCases)
        func splitOutputs(kind: CoreKind) throws {
            for fmgen in EmulatorCore.hasFeature(.fmgen, kind: kind) ? [false, true] : [false] {
                for board: UInt8 in [0x22, 0x83] {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let source = Sound.Source(name: "split", board: board,
                                              writes: Tone.fm.opnaWrites + Tone.ssg.opnaWrites, hz: Tone.fm.hz)
                    let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: fmgen, kind: kind)
                    let state = base.appending(path: "split.np2s")
                    try core.saveState(to: state)
                    for resume in [false, true] {
                        if resume {
                            core.reset()
                            try core.loadState(from: state)
                        }
                        for fm in [true, false] {
                            try core.setSetting("volume_F", to: fm ? "64" : "0")
                            try core.setSetting("volume_S", to: fm ? "0" : "64")
                            _ = AudioRateTests.capture(core, frames: 8)
                            let samples = Sound.measure(core).samples
                            var peak = [0, 0]
                            for (i, sample) in samples.enumerated() {
                                peak[i & 1] = max(peak[i & 1], abs(Int(sample)))
                            }
                            let side = fm == (board == 0x22) ? 0 : 1
                            #expect(peak[side] > 1500)
                            #expect(peak[1 - side] == 0, "board \(board), fmgen \(fmgen), FM \(fm), reload \(resume)")
                        }
                    }
                }
            }
        }

        /// A state identifies the actual engine. Loading it overrides the
        /// current engine until reset, without changing the user's setting.
        @Test(arguments: CoreKind.allCases)
        func engineSwitchOnLoad(kind: CoreKind) throws {
            let optional = EmulatorCore.hasFeature(.fmgen, kind: kind)
            #expect(optional == (ProcessInfo.processInfo.environment["NP2A_FMGEN"] == "1"))
            #expect(EmulatorCore.settingDefault("USEFMGEN", kind: kind) == (optional ? "false" : nil))
            guard optional else { return }
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            for board: UInt8 in [0x04, 0x20, 0x70] {
                let source = Sound.Source(name: "FM", board: board, writes: Tone.fm.opnaWrites, hz: Tone.fm.hz)
                for fmgen in [true, false] {
                    let state = base.appending(path: "other.np2s")
                    let expected: Int
                    do {
                        let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: fmgen, kind: kind)
                        expected = Sound.peak(Sound.measure(core))
                        try core.saveState(to: state)
                    }
                    let other = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: !fmgen, kind: kind)
                    let original = Sound.peak(Sound.measure(other))
                    #expect(abs(expected - original) > 500)
                    try other.loadState(from: state)
                    let resumed = Sound.peak(Sound.measure(other))
                    #expect(abs(resumed - expected) < 80, "\(kind) \(board) fmgen \(fmgen)")
                    #expect(other.setting("USEFMGEN") == (fmgen ? "false" : "true"))
                    if board == 0x70 {
                        // WaveStar's hardware mixer must follow the loaded chip.
                        try other.debugOut8(port: 0xa466, value: 15)
                        _ = Sound.measure(other)
                        #expect(Sound.peak(Sound.measure(other)) == 0, "WaveStar \(kind), fmgen \(fmgen)")
                        try other.debugOut8(port: 0xa466, value: 0)
                        _ = Sound.measure(other)
                        #expect(abs(Sound.peak(Sound.measure(other)) - expected) < 80)
                    }
                    try other.setSetting("volume_F", to: "0")
                    _ = Sound.measure(other)
                    #expect(Sound.peak(Sound.measure(other)) == 0)
                    try other.setSetting("volume_F", to: "64")
                    other.reset()
                    _ = AudioRateTests.capture(other, frames: AudioRateTests.toneFrom)
                    #expect(abs(Sound.peak(Sound.measure(other)) - original) < 80)
                }
            }
        }

        private static func startPCM86(_ core: EmulatorCore, pan: UInt8, gain: UInt8, level: UInt8 = 32) throws {
            try core.debugOut8(port: 0xa468, value: 8) // reset FIFO
            try core.debugOut8(port: 0xa468, value: 0)
            try core.debugOut8(port: 0xa46a, value: pan)
            try core.debugOut8(port: 0xa466, value: 0xaf - gain)
            for i in 0..<3000 {
                try core.debugOut8(port: 0xa46c, value: i % 100 < 50 ? level : 0 &- level)
            }
            try core.debugOut8(port: 0xa468, value: 0x80)
        }

        private static func rhythm(_ port: UInt16) -> [(UInt16, UInt8)] {
            [(port, 0x11), (port + 2, 0x3f), (port, 0x18), (port + 2, 0xdf),
             (port, 0x10), (port + 2, 1)]
        }

        private static func rhythmSamples(at base: URL, level: Int16) throws {
            let rate = 22_050
            let drum = (0..<(5 * rate)).map { Int16($0 % 50 < 25 ? level : -level) }
            for name in ["bd", "sd", "top", "hh", "tom", "rim"] {
                let samples = name == "bd" ? drum : [Int16](repeating: 0, count: 64)
                try AudioRateTests.wavFile(samples, rate: rate)
                    .write(to: base.appending(path: "2608_\(name).wav"))
            }
        }

        /// Play a square wave through the 86 FIFO at 44.1 kHz. The hardware
        /// volume and the PCM control act independently of FM and SSG.
        @Test(arguments: CoreKind.allCases)
        func pcm86Mixer(kind: CoreKind) throws {
            for fmgen in Sound.fmgenChoices {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let source = Sound.Source(name: "pcm86", board: 0x04, hz: 441)
                let core = try Self.boot(base, source, kind, writes: [], fmgen: fmgen)
                let context = "\(kind), fmgen \(fmgen)"
                func play(_ pan: UInt8, pcm: Int, gain: UInt8 = 15) throws -> [Int] {
                    try core.setSetting("volume_P", to: String(pcm))
                    try Self.startPCM86(core, pan: pan, gain: gain)
                    let samples = AudioRateTests.capture(core, frames: 12).samples
                    var peaks = [0, 0]
                    for (i, sample) in samples.enumerated() {
                        peaks[i & 1] = max(peaks[i & 1], abs(Int(sample)))
                    }
                    return peaks
                }
                let left = try play(0x60, pcm: 64)
                try core.setSetting("volume_F", to: "0")
                try core.setSetting("volume_S", to: "0")
                let right = try play(0x50, pcm: 64)
                let full = try play(0x60, pcm: 128)
                let muted = try play(0x50, pcm: 0)
                let hardwareMute = try play(0x60, pcm: 64, gain: 0)
                #expect(left == [7680, 0], "\(context)")
                #expect(right == [0, 7680], "\(context)")
                #expect(full == [15360, 0], "\(context)")
                #expect(muted == [0, 0], "\(context)")
                #expect(hardwareMute == [0, 0], "\(context)")
            }
        }

        private static func adpcmLoop(at base: UInt16) -> [(UInt16, UInt8)] {
            var writes: [(UInt16, UInt8)] = []
            func reg(_ r: UInt8, _ v: UInt8) {
                writes.append((base + 4, r))
                writes.append((base + 6, v))
            }
            reg(0, 1)
            reg(1, 0xc0)
            reg(2, 0)
            reg(3, 0)
            reg(4, 7)
            reg(5, 0)
            reg(0, 0x60)
            for i in 0..<32 { reg(8, i < 16 ? 0x11 : 0x99) }
            reg(0, 1)
            reg(9, 0)
            reg(10, 0x40)
            reg(11, 0xff)
            reg(0, 0xb0)
            return writes
        }

        /// The 86 with optional ADPCM memory can play all five sections
        /// at once. Check the actual mixer against the sum of the isolated
        /// recordings, with the guest programming every section on every run.
        @Test(arguments: CoreKind.allCases)
        func combined86Mixer(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            try Self.rhythmSamples(at: base, level: 3_000)
            var writes: [(UInt16, UInt8)] = [(0xa460, 1)]
            writes += Self.ports(.fm, at: 0x188)
            writes += Self.ports(.ssg, at: 0x188)
            writes += Self.adpcmLoop(at: 0x188)
            writes += Self.rhythm(0x188)
            let controls = ["volume_F", "volume_S", "volume_A", "volume_R", "volume_P"]
            for fmgen in Sound.fmgenChoices {
                let context = "\(kind), fmgen \(fmgen)"
                func capture(_ solo: String?) throws -> [Int16] {
                    let volumes = controls.map { ($0, solo == nil || $0 == solo ? "64" : "0") }
                    let source = Sound.Source(name: "all", board: 0x14, settings: volumes, hz: Tone.fm.hz)
                    let core = try Self.boot(base, source, kind, writes: writes, fmgen: fmgen)
                    try Self.startPCM86(core, pan: 0x60, gain: 15, level: 16)
                    return AudioRateTests.capture(core, frames: 8).samples
                }
                let parts = try controls.map { try capture($0) }
                let mix = try capture(nil)
                try #require(!mix.isEmpty && parts.allSatisfy { $0.count == mix.count })
                let peaks = parts.map { $0.lazy.map { abs(Int($0)) }.max() ?? 0 }
                #expect(peaks.allSatisfy { $0 > 100 }, "\(context) \(peaks)")
                let expected = mix.indices.map { i in parts.reduce(0) { $0 + Int($1[i]) } }
                let mismatch = mix.indices.first { Int(mix[$0]) != expected[$0] }
                #expect(mismatch == nil, "\(context), first mismatch at \(mismatch ?? -1)")
            }
        }

        /// Program opposite pans and signed 9-bit DAC values through real
        /// guest OUT instructions. The Spark Board applies optSPB_X to the
        /// whole mix. PX has fixed ports and no such second reversal.
        @Test(arguments: CoreKind.allCases)
        func ym3438StereoDAC(kind: CoreKind) throws {
            typealias Writes = [(UInt16, UInt8)]
            func dac(_ base: UInt16, pan: UInt8, data: UInt8) -> Writes {
                [(base + 4, 0xb6), (base + 6, pan), (base, 0x2a), (base + 2, data),
                 (base, 0x2c), (base + 2, 8), (base, 0x2b), (base + 2, 0x80)]
            }
            let first = dac(0x588, pan: 0x40, data: 0xe1) // +195
            let second = dac(0x488, pan: 0x80, data: 0x1b) // -201
            for board: UInt8 in [0x40, 0x30, 0x50] {
                for reverse in [false, true] {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    let spark = board == 0x40
                    let source = Sound.Source(name: "DAC", board: board, settings: [
                        ("optSPB_X", String(reverse)), ("volume_F", "64")
                    ], hz: 0)
                    let core = try Self.boot(base, source, kind, writes: spark ? first : first + second)
                    let state = base.appending(path: "dac.np2s")
                    try core.saveState(to: state)
                    let left: Int16 = spark && reverse ? 0 : 6240
                    let right: Int16 = spark ? (reverse ? 6240 : 0) : -6432
                    for resume in [false, true] {
                        if resume {
                            core.reset()
                            try core.loadState(from: state)
                        }
                        let pcm = Sound.measure(core).samples.suffix(1024)
                        let context = "\(kind), board \(String(board, radix: 16)), reverse \(reverse), resume \(resume)"
                        try #require(pcm.count == 1024, "\(context)")
                        let matches = pcm.enumerated().allSatisfy { $0.element == ($0.offset.isMultiple(of: 2) ? left : right) }
                        #expect(matches, "\(context), expected \(left)/\(right), got \(Array(pcm.prefix(2)))")
                    }
                }
            }
        }


        /// An emulated OPNA must not add voices to sockets with fewer sections.
        /// The same command stream must work on boards that have the hardware.
        @Test(arguments: CoreKind.allCases)
        func boardCapabilities(kind: CoreKind) throws {
            typealias Writes = [(UInt16, UInt8)]
            let enable: Writes = [(0xa460, 1)]
            let adpcm = enable + Self.adpcmLoop(at: 0x188)
            let spark = Self.ports(.ssg, at: 0x588) + Self.rhythm(0x588) + Self.adpcmLoop(at: 0x588)
            let px = Self.ports(.ssg, at: 0x488) + Self.ports(.ssg, at: 0x588)
            let cases: [(UInt8, Writes, Bool)] = [
                (0x40, spark, false), (0x30, px, false), (0x50, px, false),
                (0x02, Self.rhythm(0x188), false), (0x04, Self.rhythm(0x188), true),
                (0x04, adpcm, false), (0x08, adpcm, false), (0x70, adpcm, false),
                (0x14, adpcm, true)
            ]
            for fmgen in Sound.fmgenChoices {
                for (board, writes, audible) in cases {
                    let base = try BootTests.makeBaseDirectory()
                    defer { try? FileManager.default.removeItem(at: base) }
                    if [0x02, 0x04, 0x40].contains(board) {
                        try Self.rhythmSamples(at: base, level: 12_000)
                    }
                    let context = "\(kind), board \(String(board, radix: 16)), fmgen \(fmgen), \(writes.count) writes"
                    let source = Sound.Source(name: "capabilities", board: board, hz: 440)
                    let core = try Self.boot(base, source, kind, writes: writes, fmgen: fmgen)
                    let peak = Sound.peak(Sound.measure(core))
                    #expect(audible ? peak > 500 : peak == 0, "\(context), peak \(peak)")
                    if !audible {
                        let file = base.appending(path: "silent.np2s")
                        try core.saveState(to: file)
                        core.reset()
                        try core.loadState(from: file)
                        #expect(Sound.peak(Sound.measure(core)) == 0, "\(context) after load")
                    }
                }
            }
        }

        /// Load a 32-byte triangle into the Speak Board's ADPCM RAM through
        /// ports 18Ch/18Eh. The sample loops with all FM slots and SSG muted.
        @Test(arguments: CoreKind.allCases)
        func speakADPCM(kind: CoreKind) throws {
            let writes = Self.adpcmLoop(at: 0x188)
            for fmgen in Sound.fmgenChoices {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let source = Sound.Source(name: "adpcm", board: 0x20, hz: 216.67)
                let core = try Self.boot(base, source, kind, writes: writes, fmgen: fmgen)
                let context = "\(kind), fmgen \(fmgen)"
                func level(_ volume: Int) throws -> Int {
                    try core.setSetting("volume_A", to: String(volume))
                    _ = AudioRateTests.capture(core, frames: 8)
                    return Sound.peak(Sound.measure(core))
                }
                let normal = try level(64)
                let state = base.appending(path: "adpcm.np2s")
                try core.saveState(to: state)
                let maximum = try level(128)
                let muted = try level(0)
                try core.loadState(from: state)
                _ = AudioRateTests.capture(core, frames: 8)
                let mutedAfterLoad = Sound.peak(Sound.measure(core))
                try core.setSetting("volume_A", to: "64")
                core.reset()
                try core.loadState(from: state)
                let resumed = Sound.peak(Sound.measure(core))
                #expect(Sound.same(normal, as: fmgen ? 1752 : 1110), "\(context)")
                #expect(Sound.same(maximum, as: fmgen ? 4662 : 2222), "\(context)")
                #expect(muted == 0, "\(context)")
                #expect(mutedAfterLoad == 0, "\(context)")
                #expect(Sound.same(resumed, as: normal), "\(context)")
            }
        }

        /// A hidden engine choice must never make a PCM-only state
        /// depend on fmgen. Exercise the actual saved file across builds.
        @Test(arguments: CoreKind.allCases)
        func statesWithoutOPN(kind: CoreKind) throws {
            let boards = SoundBoard.all.filter { !$0.hasOPN }
            #expect(Set(boards.map(\.id)) == [0x00, 0x01, 0x41, 0x43, 0x60, 0x80])
            guard let path = ProcessInfo.processInfo.environment["NP2A_TEST_FMGEN_STATE"] else { return }
            let directory = URL(fileURLWithPath: path, isDirectory: true)
            let optional = EmulatorCore.hasFeature(.fmgen, kind: kind)
            if optional {
                try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            }
            for board in boards where board.isAvailable(in: kind) {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let url = directory.appending(path: "\(kind)-\(board.id)-no-opn.np2s")
                var source = Sound.Source(Tone.beeper)
                source.board = board.id
                if optional {
                    let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: true, kind: kind)
                    try core.ejectFloppy(drive: 0)
                    #expect(Sound.plays(Sound.measure(core), source))
                    try core.saveState(to: url)
                } else {
                    let core = try Sound.core(for: source, base: base, rate: 44_100, fmgen: false, kind: kind)
                    do {
                        try core.loadState(from: url)
                        #expect(Sound.plays(Sound.measure(core), source))
                    } catch {
                        Issue.record("Failed to load \(board.name) on \(kind) without fmgen: \(error)")
                    }
                }
            }
        }

        /// Run the optional build first with the same temporary directory.
        /// A ymfm-fix state must also work in the default build. An fmgen
        /// state requires the optional build and must give a clear error.
        @Test(arguments: CoreKind.allCases)
        func fmEngineStatesAcrossBuilds(kind: CoreKind) async throws {
            guard let path = ProcessInfo.processInfo.environment["NP2A_TEST_FMGEN_STATE"] else { return }
            let directory = URL(fileURLWithPath: path, isDirectory: true)
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let optional = EmulatorCore.hasFeature(.fmgen, kind: kind)
            for fmgen in [false, true] {
                let name = fmgen ? "fmgen" : "ymfm"
                let url = directory.appending(path: "\(kind)-\(name).np2s")
                let source = Sound.Source(Tone.fm)
                if optional {
                    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                    let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: fmgen, kind: kind)
                    try core.ejectFloppy(drive: 0)
                    #expect(Sound.plays(Sound.measure(core), source))
                    try core.saveState(to: url)
                    continue
                }
                try #require(FileManager.default.fileExists(atPath: url.path))
                let core = try Sound.toneCore(source, base: base, rate: 44_100, fmgen: false, kind: kind)
                if fmgen {
                    while core.pollMessage() != nil {}
                    let disk = core.floppyState(drive: 0)
                    try #require(disk.isReady)
                    let before = core.frameCount
                    let memory = try core.readMemory(address: 0, count: 0x10000)
                    #expect(throws: EmulatorError.fmgenRequired) { try core.loadState(from: url) }
                    #expect(core.pollMessage() == nil)
                    #expect(core.frameCount == before)
                    #expect(core.floppyState(drive: 0) == disk)
                    #expect(try core.readMemory(address: 0, count: 0x10000) == memory)
                    #expect(Sound.plays(Sound.measure(core), source))
                    // The refusal must not carry over to a compatible state.
                    try core.loadState(from: directory.appending(path: "\(kind)-ymfm.np2s"))
                } else {
                    try core.loadState(from: url)
                }
                #expect(core.floppyState(drive: 0).path == nil)
                #expect(Sound.plays(Sound.measure(core), source))
            }
            guard !optional else { return }

            // Auto-resume on launch can still recover the original files.
            let file = ResumeFile(url: base.appending(path: "resume.np2s"), kind: kind)
            let saved = directory.appending(path: "\(kind)-fmgen.np2s")
            try FileManager.default.copyItem(at: saved, to: file.url)
            let record = ResumeFile.Record(version: ResumeFile.Record.currentVersion, mode: kind,
                                           tracker: ResetTracker(), images: [])
            let data = try JSONEncoder().encode(record)
            try data.write(to: file.recordURL)
            let session = EmulatorSession()
            try await session.start(configuration: SessionTests.configuration(base: base), kind: kind,
                                    audio: nil, paused: true)
            for _ in 0..<2 {
                #expect(await file.load(into: session) == .fmgenRequired)
                #expect(session.runState == .paused)
                #expect(FileManager.default.contentsEqual(atPath: file.url.path, andPath: saved.path))
                #expect(try Data(contentsOf: file.recordURL) == data)
            }
            await session.stop()
            #expect(file.exists)
        }
    }
}
