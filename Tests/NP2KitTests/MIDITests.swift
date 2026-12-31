//
// MIDITests.swift: the MIDI boards play through NeiroKit's SoundFont
// synthesizer (np2a_midi.c), with NeiroKit's generated test SoundFont
// (NeiroTestSupport).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit
#if NP2A_MIDI
import NeiroTestSupport
#endif

extension BootTests {
    /// MIDI output. The tests drive the MPU-PC98II as a guest in UART mode
    /// would, between frames: 3Fh to the command port, then MIDI bytes to
    /// the data port. Builds without MIDI output (NP2A_MIDI=0) skip them.
    @MainActor
    @Suite(.enabled(if: EmulatorCore.hasFeature(.midi, kind: .pc9821), "this build has no MIDI output (NP2A_MIDI=0)"))
    struct MIDITests {
        typealias Capture = AudioRateTests.Capture

        /// The MPU-PC98II's ports at the default optMPU98 (82h).
        static let mpuData: UInt16 = 0xe0d0
        static let mpuCommand: UInt16 = 0xe0d2
        /// NeiroTestSupport's bank (Vendor/NeiroKit/Docs/Host.md): one looped
        /// sine of peak 16384 (half scale); note 69 sounds at 440 Hz in bank 0
        /// program 0 and bank 128 program 0, at 880 Hz in bank 0 program 1.
        static let a4Note: UInt8 = 69
        static let a4Frequency = 440.0
        /// Its documented level: one voice at velocity 127, CC7 and CC11 127,
        /// centre pan and gain g peaks at g / sqrt(2) of full scale per
        /// channel, half that for this half-scale sine: about 5,793 at
        /// NeiroKit's default gain 0.5, NP2A's at volume_V 64.
        static func referencePeak(gain: Double) -> Double {
            gain / 2.0.squareRoot() * 0.5 * 32768
        }
        static let noteOn: [UInt8] = [0x90, a4Note, 0x64]
        /// CC7 and CC11 to 127, then a note at velocity 127 (the reference level).
        static let unityNote: [UInt8] = [0xb0, 0x07, 0x7f, 0xb0, 0x0b, 0x7f, 0x90, a4Note, 0x7f]
        /// Video frames after a reset by which the BIOS's beep (frames 23
        /// to 26) is over.
        static let settle = 40

        /// Writes NeiroTestSupport's bank into base (once): test.sf2 with the
        /// bank's default title, or "<name>.sf2" titled name.
        static func soundFont(in base: URL, name: String? = nil) throws -> URL {
            #if NP2A_MIDI
            let url = base.appending(path: name.map { "\($0).sf2" } ?? "test.sf2")
            if !FileManager.default.fileExists(atPath: url.path) {
                if let name {
                    try TestSoundFont.write(to: url, name: name)
                } else {
                    try TestSoundFont.write(to: url)
                }
            }
            return url
            #else
            throw EmulatorError.failed
            #endif
        }

        /// A core with the MPU-PC98II on (and the given settings, applied by
        /// a reset), then the SoundFont, if any, chosen live; run past the
        /// reset's beep with its audio drained.
        static func core(base: URL, rate: UInt32 = 44_100, soundFont: URL?,
                         settings: [(String, String)] = [], kind: CoreKind = .pc9821) throws -> EmulatorCore {
            let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: rate), kind: kind)
            try core.setSetting("USEMPU98", to: "true")
            for (key, value) in settings {
                try core.setSetting(key, to: value)
            }
            core.reset()
            if let soundFont {
                try core.setSetting("sf2_file", to: soundFont.path)
            }
            _ = AudioRateTests.capture(core, frames: settle)
            return core
        }

        /// UART mode (3Fh; ignored once in UART mode), then the bytes.
        static func send(_ core: EmulatorCore, _ bytes: [UInt8], data: UInt16 = mpuData,
                         command: UInt16 = mpuCommand) throws {
            try core.debugOut8(port: command, value: 0x3f)
            for byte in bytes {
                try core.debugOut8(port: data, value: byte)
            }
        }

        /// Largest absolute sample from video frame first on.
        static func peak(_ capture: Capture, fromFrame first: Int = 0) -> Int {
            let start = first == 0 ? 0 : capture.pulled[first - 1] * 2
            return capture.samples[start...].map { abs(Int($0)) }.max() ?? 0
        }

        static func rms(_ capture: Capture) -> Double {
            guard !capture.samples.isEmpty else { return 0 }
            let sum = capture.samples.reduce(0.0) { $0 + Double($1) * Double($1) }
            return (sum / Double(capture.samples.count)).squareRoot()
        }

        static func hash(_ samples: [Int16]) -> UInt64 {
            samples.reduce(UInt64(0xcbf2_9ce4_8422_2325)) {
                ($0 ^ UInt64(UInt16(bitPattern: $1))) &* 0x0000_0100_0000_01b3
            }
        }

        static func near(_ value: Double, _ reference: Double, within fraction: Double) -> Bool {
            abs(value - reference) <= fraction * reference
        }

        static func isA4(_ hz: Double?) -> Bool {
            hz.map { near($0, a4Frequency, within: 0.02) } == true
        }

        /// 1: the defaults of the MIDI settings.
        @Test(arguments: CoreKind.allCases) func defaults(kind: CoreKind) {
            #expect(EmulatorCore.hasFeature(.midi, kind: kind))
            #expect(EmulatorCore.settingDefault("USEMPU98", kind: kind) == "true")
            #expect(EmulatorCore.settingDefault("volume_V", kind: kind) == "64")
            #expect(EmulatorCore.settingInfo("volume_V", kind: kind)?.minimum == 0)
            #expect(EmulatorCore.settingInfo("volume_V", kind: kind)?.maximum == 128)
            #expect(EmulatorCore.settingDefault("sf2_file", kind: kind) == "")
            for key in ["mpu98mod", "smpuAmod", "smpuBmod"] {
                #expect(EmulatorCore.settingDefault(key, kind: kind) == "0", "\(key)")
                #expect(EmulatorCore.settingInfo(key, kind: kind)?.maximum == 10, "\(key)")
            }
        }

        /// 2: with no SoundFont the board has no host side.
        @Test func noSoundFont() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: nil)
            let status = try core.midiStatus()
            #expect(status.soundFont == .none)
            #expect(status.boards == [.mpu98II])
            #expect(status.ports.isEmpty && status.synths.isEmpty)
            try Self.send(core, Self.noteOn)
            let capture = AudioRateTests.capture(core, frames: 10)
            #expect(try core.midiStatus().bytes == 0)
            #expect(Self.peak(capture) == 0)
        }

        /// 3: the WaveStar's MPU port reaches write() while the port is
        /// disconnected; with a SoundFont the same bytes sound.
        @Test func writeThroughADisconnectedHandle() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: nil, settings: [("SNDboard", "70")])
            try Self.send(core, Self.noteOn)
            let silent = AudioRateTests.capture(core, frames: 10)
            #expect(try core.midiStatus().bytes == 0)
            #expect(Self.peak(silent) == 0)
            try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
            try Self.send(core, Self.noteOn)
            let sound = AudioRateTests.capture(core, frames: 10)
            #expect(try core.midiStatus().bytes >= 3)
            #expect(Self.peak(sound) > 0)
        }

        /// 4: a missing SoundFont is a state, not an error: the port is
        /// connected and takes bytes, silently; np2a.ini keeps the path. A
        /// core that starts with a usable SoundFont in np2a.ini (as the app
        /// at launch) plays at once.
        @Test func missingFile() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let missing = base.appending(path: "missing.sf2")
            do {
                let core = try Self.core(base: base, soundFont: missing)
                let status = try core.midiStatus()
                #expect(status.soundFont == .notFound)
                #expect(status.ports == [.mpu98II] && status.synths.isEmpty)
                #expect(!status.detail.isEmpty)
                try Self.send(core, Self.noteOn)
                let capture = AudioRateTests.capture(core, frames: 10)
                #expect(try core.midiStatus().bytes >= 3)
                #expect(Self.peak(capture) == 0)
                try core.saveSettings()
            }
            var configuration = AudioRateTests.configuration(base: base, rate: 44_100)
            configuration.loadSettings = true
            do {
                let core = try EmulatorCore(configuration: configuration)
                #expect(core.setting("sf2_file") == missing.path)
                let status = try core.midiStatus()
                #expect(status.soundFont == .notFound && status.ports == [.mpu98II])
                try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
                try core.saveSettings()
            }
            let core = try EmulatorCore(configuration: configuration)
            let status = try core.midiStatus()
            #expect(status.soundFont == .loaded && status.ports == [.mpu98II] && status.synths == [.mpu98II])
            _ = AudioRateTests.capture(core, frames: Self.settle)
            try Self.send(core, Self.noteOn)
            let capture = AudioRateTests.capture(core, frames: 5)
            #expect(Self.peak(capture) > 0)
            #expect(try core.midiStatus().activeVoices >= 1)
        }

        /// 4b: a file that is no SoundFont: NeiroKit's error becomes NP2A's
        /// problem code; the port stays connected and silent. A descriptor the
        /// frontend opened (as a sandboxed app would) loads in its place.
        @Test(arguments: CoreKind.allCases) func unusableFileAndDescriptor(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let bad = base.appending(path: "bad.sf2")
            try Data("not a SoundFont".utf8).write(to: bad)
            let core = try Self.core(base: base, soundFont: nil, kind: kind)
            let font = try Self.soundFont(in: base)
            let handle = try FileHandle(forReadingFrom: font)
            #expect(throws: EmulatorError.invalidState) { try core.loadSoundFont(fileDescriptor: handle.fileDescriptor) }
            #expect(throws: EmulatorError.invalidArgument) { try core.loadSoundFont(fileDescriptor: -1) }

            try core.setSetting("sf2_file", to: bad.path)
            var status = try core.midiStatus()
            #expect(status.soundFont == .unusable && status.problem == .notSoundFont)
            #expect(status.ports == [.mpu98II] && status.synths.isEmpty && !status.detail.isEmpty)

            try core.loadSoundFont(fileDescriptor: handle.fileDescriptor)
            try handle.close()
            status = try core.midiStatus()
            #expect(status.soundFont == .loaded && status.problem == .none && status.synths == [.mpu98II])
            #expect(core.setting("sf2_file") == bad.path)
            try Self.send(core, Self.noteOn)
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) > 0)

            // The bank read from the descriptor outlives a reset and a new
            // rate: nothing opens the sf2_file path again.
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            status = try core.midiStatus()
            #expect(status.soundFont == .loaded && status.problem == .none && status.synths == [.mpu98II])
            try core.setSetting("SampleHz", to: "48000")
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            #expect(core.audioSampleRate == 48_000)
            status = try core.midiStatus()
            #expect(status.soundFont == .loaded && status.problem == .none && status.synths == [.mpu98II])
            try Self.send(core, Self.noteOn)
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) > 0)

            // Setting sf2_file again opens its path.
            try core.setSetting("sf2_file", to: "")
            try core.setSetting("sf2_file", to: bad.path)
            #expect(try core.midiStatus().soundFont == .unusable)
        }

        /// 4c: the status names the bank in use. Two test banks that differ
        /// only in their title (NeiroTestSupport, NeiroKit 0.5.2) replace
        /// each other by path and by descriptor; a reset keeps the bank read
        /// from a descriptor while sf2_file names the other file.
        @Test func soundFontNameFollowsTheReplacement() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            // Titles of the same length: the files differ only in the title.
            let a = try Self.soundFont(in: base, name: "Bank A")
            let b = try Self.soundFont(in: base, name: "Bank B")
            let (bytesA, bytesB) = (try Data(contentsOf: a), try Data(contentsOf: b))
            #expect(bytesA.count == bytesB.count && bytesA != bytesB)
            let core = try Self.core(base: base, soundFont: a)
            func expectBank(_ name: String, _ context: String) throws {
                let status = try core.midiStatus()
                #expect(status.soundFont == .loaded && status.problem == .none && status.synths == [.mpu98II],
                        "\(context)")
                #expect(status.name == name && status.presetCount == 3, "\(context): \(status.name)")
            }
            func load(_ url: URL) throws {
                let handle = try FileHandle(forReadingFrom: url)
                defer { try? handle.close() }
                try core.loadSoundFont(fileDescriptor: handle.fileDescriptor)
            }
            try expectBank("Bank A", "the first path")
            try core.setSetting("sf2_file", to: b.path)
            try expectBank("Bank B", "another path")

            try load(a)
            try expectBank("Bank A", "a descriptor")
            #expect(core.setting("sf2_file") == b.path)
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            try expectBank("Bank A", "the descriptor's bank after a reset")
            try load(b)
            try expectBank("Bank B", "another descriptor")
            try Self.send(core, Self.noteOn)
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) > 0)

            try core.setSetting("sf2_file", to: a.path)
            try expectBank("Bank A", "the first path again")
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            try expectBank("Bank A", "the path's bank after a reset")
        }

        /// 5: UART bytes become sound.
        @Test(arguments: CoreKind.allCases) func uartToPCM(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            let status = try core.midiStatus()
            #expect(status.soundFont == .loaded && status.problem == .none && !status.name.isEmpty)
            #expect(status.presetCount == 3)
            #expect(status.ports == [.mpu98II] && status.synths == [.mpu98II])
            try Self.send(core, Self.noteOn)
            let capture = AudioRateTests.capture(core, frames: 5)
            #expect(Self.peak(capture) > 0)
            #expect(try core.midiStatus().activeVoices >= 1)
            #expect(core.driveStatus.midiActivity)
            let unit = try core.debugMIDI().units[0]
            #expect(unit.registered && unit.mixed && unit.synth && unit.connected && unit.board)
        }

        /// 6: the pitch of A4, after a reset at the same rate (the synth is
        /// created again with its gain) and at another rate.
        @Test func pitchResetAndRate() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            func measure() throws -> (hz: Double?, peak: Int) {
                try Self.send(core, Self.noteOn)
                let capture = AudioRateTests.capture(core, frames: 20)
                return (capture.frequency(from: 2, to: 19), Self.peak(capture, fromFrame: 2))
            }
            let first = try measure()
            #expect(Self.isA4(first.hz), "\(String(describing: first.hz))")
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            #expect(try core.debugMIDI().units[0].synth)
            #expect(try core.midiStatus().activeVoices == 0)
            let again = try measure()
            #expect(Self.isA4(again.hz), "\(String(describing: again.hz))")
            #expect(Self.near(Double(again.peak), Double(first.peak), within: 0.05), "peak \(again.peak), before \(first.peak)")
            try core.setSetting("SampleHz", to: "48000")
            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            #expect(core.audioSampleRate == 48_000)
            let other = try measure()
            #expect(Self.isA4(other.hz), "\(String(describing: other.hz))")
            #expect(other.peak > 0)
        }

        /// 7: a reset the guest causes (an unknown IDE command; the reset
        /// comes at the end of the frame) silences the synthesizer; the next
        /// note sounds.
        @Test func guestReset() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let disk = base.appending(path: "ide.hdi")
            try EmulatorCore.createHardDisk(at: disk, format: .hdi, sizeMB: 5)
            let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: 44_100))
            try core.setSetting("USEMPU98", to: "true")
            try core.setHardDisk(.ide(0), url: disk)
            core.reset()
            try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
            _ = AudioRateTests.capture(core, frames: Self.settle)
            try Self.send(core, Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            #expect(try core.midiStatus().activeVoices >= 1)
            let before = try core.debugExit().count
            try core.debugOut8(port: 0x064e, value: 0xff)
            _ = AudioRateTests.capture(core, frames: 1)
            #expect(try core.debugExit().count == before + 1)
            #expect(try core.midiStatus().activeVoices == 0)
            let quiet = AudioRateTests.capture(core, frames: 10)
            #expect(Self.peak(quiet, fromFrame: 2) == 0)
            try Self.send(core, Self.noteOn)
            let sound = AudioRateTests.capture(core, frames: 5)
            #expect(Self.peak(sound) > 0)
        }

        /// 8: MIDI panic. Automatic releases the notes and keeps the setup;
        /// an explicit module resets the synthesizer.
        @Test func panic() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            try Self.send(core, [0xc0, 0x01] + Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            #expect(try core.midiStatus().activeVoices >= 1)
            try core.midiPanic()
            _ = AudioRateTests.capture(core, frames: 5)
            #expect(try core.midiStatus().activeVoices == 0)
            #expect(try core.debugMIDI().units[0].parts[0].program == 1)

            try core.setSetting("mpu98mod", to: "1")
            try Self.send(core, [0xc0, 0x01] + Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            #expect(try core.debugMIDI().units[0].parts[0].program == 1)
            try core.midiPanic()
            _ = AudioRateTests.capture(core, frames: 5)
            #expect(try core.midiStatus().activeVoices == 0)
            #expect(try core.debugMIDI().units[0].parts[0].program == 0)
        }

        /// 9: a held note plays at the reference level at the midpoint
        /// and reaches twice its amplitude at the top of the slider.
        @Test(arguments: CoreKind.allCases) func volume(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            #expect(core.setting("volume_V") == "64")
            try Self.send(core, Self.unityNote)
            for level in [64, 32, 96, 128, 0, 64] {
                try core.setSetting("volume_V", to: String(level))
                let peak = Self.peak(AudioRateTests.capture(core, frames: 10), fromFrame: 2)
                let gain = Double(level) / 128
                #expect(try core.debugMIDI().gain == Float(gain))
                #expect(Self.near(Double(peak), Self.referencePeak(gain: gain), within: 0.02),
                        "\(peak) at \(level), reference \(Self.referencePeak(gain: gain))")
                #expect(try core.midiStatus().activeVoices >= 1)
            }
            #expect(throws: EmulatorError.self) { try core.setSetting("volume_V", to: "129") }
            #expect(core.setting("volume_V") == "64")
            #expect(core.setting("volume_F") == "64")
        }

        /// The saved maximum must also reach a newly created synthesizer.
        @Test(arguments: CoreKind.allCases) func savedVolume(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            do {
                let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
                try core.setSetting("volume_V", to: "128")
                try core.saveSettings()
            }
            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: kind)
            #expect(core.setting("volume_V") == "128")
            _ = AudioRateTests.capture(core, frames: Self.settle)
            try Self.send(core, Self.unityNote)
            let peak = Self.peak(AudioRateTests.capture(core, frames: 10), fromFrame: 2)
            #expect(Self.near(Double(peak), Self.referencePeak(gain: 1), within: 0.02))
        }

        #if NP2A_MIDI
        /// NeiroKit 0.7 and later interpret 50 stored SF2 attenuation units
        /// as 2 dB. Check the PCM after mixing through each machine's MPU.
        @Test(arguments: CoreKind.allCases) func soundFontAttenuation(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            var bank = TestSoundFont.data()
            // In the test bank's preset generators, replace program 1's
            // octave shift with initialAttenuation, keeping the sample at A4.
            let pgen = try #require(bank.range(of: Data("pgen".utf8)))
            let start = pgen.upperBound + 4 + 4 // chunk size, program 0's instrument
            let generator = start..<(start + 4)
            try #require(generator.upperBound <= bank.endIndex)
            try #require(bank[generator] == Data([51, 0, 12, 0]))
            bank.replaceSubrange(generator, with: [48, 0, 50, 0])
            let font = base.appending(path: "attenuated.sf2")
            try bank.write(to: font)
            let core = try Self.core(base: base, soundFont: font, kind: kind)
            try Self.send(core, [0xc0, 1] + Self.unityNote)
            let peak = Self.peak(AudioRateTests.capture(core, frames: 10), fromFrame: 2)
            try #require(peak > 0)
            let drop = 20 * log10(Self.referencePeak(gain: 0.5) / Double(peak))
            #expect(abs(drop - 2) < 0.1, "attenuation \(drop) dB at peak \(peak)")
        }
        #endif

        /// 10: a state save leaves a held note sounding at its level.
        @Test(arguments: CoreKind.allCases) func stateSave(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            try Self.send(core, Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            let before = Self.rms(AudioRateTests.capture(core, frames: 11))
            try core.saveState(to: base.appending(path: "midi.np2s"))
            let after = Self.rms(AudioRateTests.capture(core, frames: 11))
            #expect(before > 0)
            #expect(Self.near(after, before, within: 0.2), "RMS \(after) after the save, \(before) before")
        }

        /// 16: the module setting configures the synthesizer's profile.
        @Test func module() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            func selection(module: Int) throws -> EmulatorCore.DebugMIDI.Part {
                try core.setSetting("mpu98mod", to: String(module))
                #expect(try core.debugMIDI().units[0].profile == module)
                try Self.send(core, [0xb0, 0x00, 0x00, 0xc0, 0x00])
                return try core.debugMIDI().units[0].parts[0]
            }
            let gm = try selection(module: 1)
            let xg = try selection(module: 6)
            #expect(gm.map != xg.map, "GM \(gm), XG \(xg)")
            // GM2 follows both XGlite profiles, preserving all earlier numbers.
            for module in 0...10 {
                try core.setSetting("mpu98mod", to: String(module))
                #expect(try core.debugMIDI().units[0].profile == module, "\(module)")
            }
            #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("mpu98mod", to: "11") }
        }

        /// Exercise XG SFX resolution through the guest UART. Retarget the
        /// generated octave sine, keeping its sample and every zone intact.
        #if NP2A_MIDI
        @Test(arguments: CoreKind.allCases)
        func xgEffectSelection(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let file = base.appending(path: "effects.sf2")
            let state = base.appending(path: "effects.s0")
            var bank = TestSoundFont.data()
            let header = try #require(bank.range(of: Data("phdr".utf8)))
            let start = header.upperBound + 4 + 38 // second SF2 preset header
            let field = start..<(start + 24)
            var original = Data("Octave".utf8)
            original.append(Data(count: 14))
            original.append(contentsOf: [1, 0, 0, 0])
            try #require(field.upperBound <= bank.count && bank[field] == original)
            var patch = Data("Wind Gust".utf8)
            patch.append(Data(count: 20 - patch.count))
            patch.append(contentsOf: [34, 0, 125, 0])
            bank.replaceSubrange(field, with: patch)
            try bank.write(to: file)
            let core = try Self.core(base: base, soundFont: file, kind: kind)
            try Self.send(core, [0xf0, 0x43, 0x10, 0x4c, 0, 0, 0x7e, 0, 0xf7]) // XG System On
            try Self.send(core, [0xb0, 0, 64, 0xb0, 32, 0, 0xc0, 34])
            let sound = try core.debugMIDI().units[0].parts[0]
            #expect(sound.map == 6 && sound.msb == 64 && sound.lsb == 0 && sound.program == 34)
            #expect(sound.hasPreset && sound.bank == 125 && sound.preset == 34)
            try Self.send(core, Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            try core.saveState(to: state)
            try Self.send(core, [0xb0, 32, 1, 0xc0, 34])
            #expect(try !core.debugMIDI().units[0].parts[0].hasPreset)
            try core.loadState(from: state)
            #expect(try core.debugMIDI().units[0].parts[0] == sound)
            let hz = AudioRateTests.capture(core, frames: 20).frequency(from: 2, to: 19)
            #expect(hz.map { Self.near($0, 2 * Self.a4Frequency, within: 0.02) } == true)
        }
        #endif

        /// Exercise both ways to select GM2 at the MPU-PC98II UART.
        /// The test bank lacks the requested variation. The same GM
        /// program should still sound, independently of the drum channel.
        @Test(arguments: CoreKind.allCases)
        func gm2ToneSelection(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            let state = base.appending(path: "gm2.s0")
            for mode in [0, 10] {
                try core.setSetting("mpu98mod", to: String(mode))
                if mode == 0 {
                    try Self.send(core, [0xf0, 0x7e, 0x7f, 9, 3, 0xf7]) // GM2 System On
                }
                try Self.send(core, [0xb0, 0, 121, 0xb0, 32, 1, 0xc0, 1,
                                     0xb9, 0, 120, 0xb9, 32, 0, 0xc9, 0])
                let unit = try core.debugMIDI().units[0]
                #expect(unit.profile == mode)
                let melody = unit.parts[0], kit = unit.parts[9]
                #expect(melody.map == 10 && melody.msb == 121 && melody.lsb == 1)
                #expect(melody.hasPreset && melody.bank == 0 && melody.preset == 1)
                #expect(kit.kind != melody.kind && kit.hasPreset && kit.bank == 128)
                try Self.send(core, Self.noteOn)
                _ = AudioRateTests.capture(core, frames: 3)
                try core.saveState(to: state)
                try Self.send(core, [0xf0, 0x7e, 0x7f, 9, 1, 0xf7]) // GM System On
                #expect(try core.debugMIDI().units[0].parts[0].map == 1)
                try core.loadState(from: state)
                let restored = try core.debugMIDI().units[0]
                #expect(restored.parts[0] == melody && restored.parts[9] == kit)
                #expect(try core.debugMIDIState().units[0].restruck == 1)
                let hz = AudioRateTests.capture(core, frames: 20).frequency(from: 2, to: 19)
                #expect(hz.map { Self.near($0, 2 * Self.a4Frequency, within: 0.02) } == true)
            }
        }

        /// RPN 0 sets the bend range. GM honours CC38's cents, while
        /// GS and XG receivers use only CC6's whole semitones.
        @Test(arguments: CoreKind.allCases)
        func guestBendRange(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            for module in [1, 4, 6, 8] { // GM, SC-88, XG, XGlite
                try core.setSetting("mpu98mod", to: String(module))
                try Self.send(core, [0xb0, 91, 0, 93, 0, 101, 0, 100, 0, 6, 0, 38, 50, 0xe0, 127, 127] + Self.noteOn)
                let capture = AudioRateTests.capture(core, frames: 20)
                let hz = try #require(capture.frequency(from: 2, to: 19))
                let expected = module == 1 ? 452.893 : Self.a4Frequency
                #expect(abs(hz - expected) < 2, "\(kind), module \(module), measured \(hz) Hz")
            }
        }

        /// GS and XG use the upper seven bits of MIDI master volume.
        /// A guest fade must reach silence without moving the host mixer.
        @Test(arguments: CoreKind.allCases)
        func guestMasterVolume(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            for module in [4, 6] { // SC-88, XG
                try core.setSetting("mpu98mod", to: String(module))
                try Self.send(core, [0xb0, 91, 0, 93, 0] + Self.unityNote)
                func master(_ high: UInt8) throws -> Int {
                    // Keep the low seven bits set, including at the end of the fade.
                    try Self.send(core, [0xf0, 0x7f, 0x7f, 4, 1, 127, high, 0xf7])
                    return Self.peak(AudioRateTests.capture(core, frames: 10), fromFrame: 4)
                }
                let before = try master(127)
                let faded = try master(0)
                let restored = try master(127)
                let label = "\(kind), module \(module)"
                #expect(before > 1000, "\(label)")
                #expect(faded == 0, "\(label), peak \(faded)")
                #expect(Self.near(Double(restored), Double(before), within: 0.02), "\(label)")
                #expect(core.setting("volume_V") == "64")
                #expect(core.setting("volume_F") == "64")
            }
        }

        /// 16b: the test bank's kit (bank 128, program 0) on channel 10; and
        /// the MT-32 module (Vendor/NeiroKit/Docs/MIDI.md), on which channels
        /// 2 to 10 play and 1 and 11 to 16 are silent.
        @Test func kitAndMT32Channels() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            try Self.send(core, [0x99, Self.a4Note, 0x7f])
            let kit = AudioRateTests.capture(core, frames: 20)
            let hz = kit.frequency(from: 4, to: 19)
            #expect(hz.map { Self.near($0, Self.a4Frequency, within: 0.02) } == true, "\(String(describing: hz))")
            #expect(try core.debugMIDI().units[0].parts[9].bank == 128)

            try core.setSetting("mpu98mod", to: "7")
            #expect(try core.debugMIDI().units[0].profile == 7)
            #expect(try core.midiStatus().activeVoices == 0)
            try Self.send(core, [0x90, Self.a4Note, 0x7f, 0x9a, Self.a4Note, 0x7f])
            _ = AudioRateTests.capture(core, frames: 3)
            #expect(try core.midiStatus().activeVoices == 0, "channels 1 and 11")
            try Self.send(core, [0x91, Self.a4Note, 0x7f])
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) > 0)
            #expect(try core.midiStatus().activeVoices == 1, "channel 2")
        }

        /// 16c: at Automatic an MT-32 reset starts an MT-32 song after an XG
        /// one (NeiroKit 0.5.1; 0.5.0 stayed in XG). A MIDI panic at
        /// Automatic only releases the notes, so XG is still set when the
        /// reset arrives: channel 1 is then silent and channel 2 has MT-32's
        /// initial program.
        @Test func automaticMT32ResetAfterXG() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            // XG System On; maps are NeiroProfile values (6 XG, 7 MT-32).
            try Self.send(core, [0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7])
            #expect(try core.debugMIDI().units[0].parts[0].map == 6)
            try core.midiPanic()
            _ = AudioRateTests.capture(core, frames: 3)
            #expect(try core.debugMIDI().units[0].parts[0].map == 6)
            // MT-32 reset (model 16h, address 7F 00 00), then a note on channel 1.
            try Self.send(core, [0xf0, 0x41, 0x10, 0x16, 0x12, 0x7f, 0x00, 0x00, 0x00, 0x01, 0xf7] + Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            let unit = try core.debugMIDI().units[0]
            let part = unit.parts[1]
            let context = "profile \(unit.profile), parts[1].map \(part.map), parts[1].program \(part.program), voices \(unit.voices)"
            #expect(unit.profile == 0, "\(context)")
            #expect(part.map == 7 && part.program == 68, "\(context)")
            #expect(unit.voices == 0, "channel 1: \(context)")
            try Self.send(core, [0x91, Self.a4Note, 0x64])
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) > 0)
            #expect(try core.debugMIDI().units[0].voices == 1, "channel 2")
        }

        /// 17: the board switch is latched at a reset.
        @Test func boardSwitchIsResetTimed() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
            try Self.send(core, Self.noteOn)
            _ = AudioRateTests.capture(core, frames: 3)
            let status = try core.midiStatus()
            let debug = try core.debugMIDI()
            try core.setSetting("USEMPU98", to: "false")
            let held = AudioRateTests.capture(core, frames: 5)
            #expect(Self.peak(held) > 0)
            var later = try core.midiStatus()
            later.activeVoices = status.activeVoices
            #expect(later == status)
            let unit = try core.debugMIDI().units[0]
            #expect(unit.board == debug.units[0].board && unit.connected == debug.units[0].connected
                    && unit.synth == debug.units[0].synth)
            core.reset()
            _ = AudioRateTests.capture(core, frames: 3)
            let off = try core.midiStatus()
            #expect(off.boards.isEmpty && off.synths.isEmpty && off.ports.isEmpty)

            try core.setSetting("USEMPU98", to: "true")
            _ = AudioRateTests.capture(core, frames: 3)
            let still = try core.midiStatus()
            #expect(still.boards.isEmpty && still.synths.isEmpty)
        }

        /// The S-MPU's ports at opt_SMPU 92h (apart from the MPU-PC98II).
        static let smpuData: UInt16 = 0xe4d0
        static let smpuCommand: UInt16 = 0xe4d2

        /// 18: the S-MPU plays each note once (port B does not mirror port
        /// A), and port B is ready while a SoundFont is chosen: after a live
        /// choice, a reset and a state load. Without one, muteB is the
        /// user's SMPUMUTB. Native mode (16-bit ports) is not tested.
        @Test(arguments: CoreKind.allCases) func smpu(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: nil,
                                     settings: [("USEMPU98", "false"), ("USE_SMPU", "true"), ("SMPUMUTB", "true")], kind: kind)
            var debug = try core.debugMIDI()
            #expect(debug.smpuMuteB && !debug.smpuPortBReady)
            try core.setSetting("SMPUMUTB", to: "false")
            core.reset()
            _ = AudioRateTests.capture(core, frames: 3)
            debug = try core.debugMIDI()
            #expect(!debug.smpuMuteB && !debug.smpuPortBReady)
            #expect(try core.midiStatus().boards == [.smpuA, .smpuB])
            let noSoundFont = base.appending(path: "no-soundfont.np2s")
            try core.saveState(to: noSoundFont)

            // A live choice.
            try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
            debug = try core.debugMIDI()
            #expect(debug.smpuMuteB && debug.smpuPortBReady)
            #expect(core.setting("SMPUMUTB") == "false")
            let status = try core.midiStatus()
            #expect(status.ports == [.smpuA, .smpuB] && status.synths == [.smpuA, .smpuB])
            func playOnce(_ context: String) throws {
                try Self.send(core, Self.noteOn)
                let capture = AudioRateTests.capture(core, frames: 5)
                #expect(Self.peak(capture) > 0, "\(context)")
                // The test SoundFont's preset has one zone: one voice a note.
                #expect(try core.midiStatus().activeVoices == 1, "\(context)")
                let units = try core.debugMIDI().units
                #expect(units[1].mixed && units[1].voices == 1 && units[2].voices == 0, "\(context)")
                try Self.send(core, [0x80, Self.a4Note, 0x00])
                _ = AudioRateTests.capture(core, frames: 10)
            }
            try playOnce("after the live choice")
            // Changing one S-MPU port must not switch the other.
            try core.setSetting("smpuBmod", to: "10")
            debug = try core.debugMIDI()
            #expect(debug.units[1].profile == 0 && debug.units[2].profile == 10)
            try core.setSetting("smpuAmod", to: "10")
            try core.setSetting("smpuBmod", to: "0")
            debug = try core.debugMIDI()
            #expect(debug.units[1].profile == 10 && debug.units[2].profile == 0)
            try playOnce("GM2 on port A")
            try core.setSetting("smpuAmod", to: "0")

            // A state round trip, and a state saved without a SoundFont
            // (muteB 0, port B not ready), loaded with one.
            let withSoundFont = base.appending(path: "soundfont.np2s")
            try core.saveState(to: withSoundFont)
            try core.loadState(from: withSoundFont)
            debug = try core.debugMIDI()
            #expect(debug.smpuMuteB && debug.smpuPortBReady)
            try core.loadState(from: noSoundFont)
            debug = try core.debugMIDI()
            #expect(debug.smpuMuteB && debug.smpuPortBReady)
            try playOnce("after a load")

            core.reset()
            _ = AudioRateTests.capture(core, frames: Self.settle)
            debug = try core.debugMIDI()
            #expect(debug.smpuMuteB && debug.smpuPortBReady)
            try playOnce("after a reset")

            // No SoundFont: port B is not ready at once (muteB stays forced
            // on until the reset); the user's setting again after the reset.
            try core.setSetting("sf2_file", to: "")
            #expect(try !core.debugMIDI().smpuPortBReady)
            core.reset()
            _ = AudioRateTests.capture(core, frames: 3)
            debug = try core.debugMIDI()
            #expect(!debug.smpuMuteB && !debug.smpuPortBReady)
        }

        /// 19: both boards at different ports: three synthesizers, and a note
        /// on each board sounds on that board.
        @Test func bothBoards() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base),
                                     settings: [("USE_SMPU", "true"), ("opt_SMPU", "92")])
            let status = try core.midiStatus()
            #expect(status.boards == Set(MIDIStatus.Port.allCases))
            #expect(status.synths == Set(MIDIStatus.Port.allCases))
            try Self.send(core, Self.noteOn)
            let mpu = AudioRateTests.capture(core, frames: 5)
            var units = try core.debugMIDI().units
            #expect(Self.peak(mpu) > 0)
            #expect(units[0].voices == 1 && units[1].voices == 0 && units[2].voices == 0)
            try Self.send(core, [0x90, 0x48, 0x64], data: Self.smpuData, command: Self.smpuCommand)
            let smpu = AudioRateTests.capture(core, frames: 5)
            units = try core.debugMIDI().units
            #expect(Self.peak(smpu) > 0)
            #expect(units[0].voices == 1 && units[1].voices == 1 && units[2].voices == 0)
            #expect(try core.midiStatus().activeVoices == 2)
        }

        /// 20: every sound board leaves room for MIDI in the core's table of
        /// streams, in both machine types and with fmgen on and off: no port
        /// is dropped, and a note sent to the MPU-PC98II and one sent to the
        /// S-MPU's port A each sound, at their pitch. Port B is muted while a
        /// SoundFont is chosen (smpu) and UART mode cannot address it, so for
        /// B only its stream is checked: registered, mixed and not dropped.
        /// The table holds 32 streams (STREAM_CBMAX in sound/sound.c,
        /// Patches/NP2kai/0003); upstream's 16 left MIDI out without fmgen on
        /// PX2 (every port) and on the 86 + 118 + Sound Blaster 16 (port B).
        /// MIDI is still registered last: should a configuration ever fill
        /// the table, MIDI is the stream left out (and reported as dropped),
        /// never a source of the emulated machine.
        @Test(arguments: CoreKind.allCases) func everySoundBoardMixesMIDI(kind: CoreKind) throws {
            let fmgenChoices = EmulatorCore.hasFeature(.fmgen, kind: kind) ? [false, true] : [false]
            for fmgen in fmgenChoices {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let core = try EmulatorCore(configuration: AudioRateTests.configuration(base: base, rate: 44_100), kind: kind)
                if EmulatorCore.hasFeature(.fmgen, kind: kind) {
                    try core.setSetting("USEFMGEN", to: fmgen ? "true" : "false")
                }
                try core.setSetting("USEMPU98", to: "true")
                try core.setSetting("USE_SMPU", to: "true")
                // The S-MPU apart from the MPU-PC98II (E0D0h): E4D0h.
                try core.setSetting("opt_SMPU", to: "92")
                try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
                for board in CoreCatalog(kind).soundBoards {
                    try core.setSetting("SNDboard", to: String(board.id, radix: 16))
                    core.reset()
                    _ = AudioRateTests.capture(core, frames: Self.settle)
                    let context = "board \(String(format: "%02X", board.id)) \(board.name), fmgen \(fmgen ? "on" : "off"), \(kind)"
                    let debug = try core.debugMIDI()
                    #expect(debug.livenessFrames > 0 && debug.streamFrames >= debug.livenessFrames, "\(context)")
                    #expect(debug.units.allSatisfy { $0.registered && $0.mixed },
                            "\(context): registered \(debug.units.map(\.registered)), mixed \(debug.units.map(\.mixed))")
                    let status = try core.midiStatus()
                    #expect(status.boards == Set(MIDIStatus.Port.allCases), "\(context)")
                    #expect(status.dropped.isEmpty, "\(context): dropped \(status.dropped.map(\.rawValue).sorted())")
                    for (unit, data, command) in [(0, Self.mpuData, Self.mpuCommand), (1, Self.smpuData, Self.smpuCommand)] {
                        try Self.send(core, Self.noteOn, data: data, command: command)
                        let capture = AudioRateTests.capture(core, frames: 20)
                        let voices = try core.debugMIDI().units.map(\.voices)
                        #expect(voices[unit] == 1 && voices.reduce(0, +) == 1, "\(context): unit \(unit), voices \(voices)")
                        let hz = capture.frequency(from: 2, to: 19)
                        #expect(Self.isA4(hz), "\(context): unit \(unit) at \(hz.map { String(format: "%.2f Hz", $0) } ?? "silence")")
                        try Self.send(core, [0x80, Self.a4Note, 0x00], data: data, command: command)
                        _ = AudioRateTests.capture(core, frames: 10)
                    }
                }
            }
        }

        /// 21: real-time bytes must neither break the message nor arm
        /// Active Sensing. Check the held note past the longest timeout (420 ms).
        @Test(arguments: CoreKind.allCases) func realTimeBytes(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
            try Self.send(core, [0xc0, 0x01, 0x90, 0xf8, Self.a4Note, 0xfe, 0x64, 0xff])
            let capture = AudioRateTests.capture(core, frames: 36)
            #expect(capture.pulled[30] > capture.rate * 420 / 1000)
            #expect(Self.peak(capture, fromFrame: 31) > 0)
            #expect(try core.midiStatus().activeVoices >= 1)
            #expect(try core.debugMIDI().units[0].parts[0].program == 1)
            // Program 1 of the test bank plays an octave up: 880 Hz.
            let hz = capture.frequency(from: 2, to: 19)
            #expect(hz.map { Self.near($0, 2 * Self.a4Frequency, within: 0.02) } == true, "\(String(describing: hz))")
        }

        /// 22: a second core in the process starts from a clean MIDI state,
        /// of the same machine type or the other (the MIDI port of each core
        /// has its own state).
        @Test(arguments: [(CoreKind.pc9821, CoreKind.pc9821), (.pc9821, .pc9801), (.pc9801, .pc9821)])
        func severalCores(first: CoreKind, second: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            do {
                let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: first)
                try Self.send(core, Self.noteOn)
                _ = AudioRateTests.capture(core, frames: 3)
                #expect(try core.midiStatus().activeVoices >= 1)
            }
            let core = try Self.core(base: base, soundFont: nil, kind: second)
            let status = try core.midiStatus()
            #expect(status.soundFont == .none && status.bytes == 0 && status.synths.isEmpty && status.activeVoices == 0)
            #expect(status.name.isEmpty && status.presetCount == 0)
            #expect(Self.peak(AudioRateTests.capture(core, frames: 5)) == 0)
        }

        /// 23: the same bytes give the same samples.
        @Test(arguments: CoreKind.allCases) func determinism(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let font = try Self.soundFont(in: base)
            func run() throws -> UInt64 {
                let core = try Self.core(base: base, soundFont: font, kind: kind)
                var samples: [Int16] = []
                let script: [[UInt8]] = [[0xc0, 0x00] + Self.noteOn, [0x90, 0x48, 0x50], [0x80, Self.a4Note, 0x00]]
                for bytes in script {
                    try Self.send(core, bytes)
                    samples += AudioRateTests.capture(core, frames: 4).samples
                }
                #expect(samples.contains { $0 != 0 })
                return Self.hash(samples)
            }
            let first = try run()
            let second = try run()
            #expect(first == second)
        }
    }
}
