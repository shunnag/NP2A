//
// BootTests.swift: headless boot of the emulator core without ROM files.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

/// The core is a process-wide singleton, so every test that starts it lives
/// in this suite or in a suite nested in it (CoreFacadeTests, SessionTests,
/// FloppyBootTests, ScriptedBootTests). .usesCore (CoreTestLock.swift) gives
/// each of these tests exclusive use of the core across the whole test
/// process; .serialized also keeps their order deterministic. A core test
/// outside this suite must carry .usesCore itself.
@Suite(.serialized, .usesCore)
struct BootTests {
    /// Output frames per emulated video frame at 44.1 kHz and the default
    /// 24.8 kHz display (56.42 Hz vertical sync).
    static let audioFramesPerVideoFrame = 44100.0 / 56.42

    /// Creates an empty base directory for one run.
    static func makeBaseDirectory() throws -> URL {
        let url = FileManager.default.temporaryDirectory
            .appendingPathComponent("np2a-tests-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    static func makeCore(base: URL, kind: CoreKind = .pc9821) throws -> EmulatorCore {
        var configuration = EmulatorConfiguration(baseDirectory: base)
        configuration.deterministic = true
        configuration.sampleRate = 44100
        return try EmulatorCore(configuration: configuration, kind: kind)
    }

    /// Runs frames, draining the audio queue after each one like an audio
    /// device would. Returns the number of audio frames pulled and a hash of
    /// the samples.
    static func run(_ core: EmulatorCore, frames: Int, frameHashes: inout [UInt64]) -> (audio: Int, hash: UInt64) {
        var buffer = [Int16](repeating: 0, count: 4096 * 2)
        var total = 0
        var hash: UInt64 = 0xcbf2_9ce4_8422_2325
        for _ in 0..<frames {
            core.runFrame()
            while true {
                let n = buffer.withUnsafeMutableBufferPointer {
                    EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 4096)
                }
                for i in 0..<(n * 2) {
                    hash ^= UInt64(UInt16(bitPattern: buffer[i]))
                    hash = hash &* 0x0000_0100_0000_01b3
                }
                total += n
                if n < 4096 { break }
            }
            frameHashes.append((try? core.withFramebuffer { $0.contentHash() }) ?? 0)
        }
        return (total, hash)
    }

    @Test(arguments: CoreKind.allCases) func bootsWithoutROMs(kind: CoreKind) throws {
        let base = try Self.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.makeCore(base: base, kind: kind)

        var hashes: [UInt64] = []
        let frames = 360
        let audio = Self.run(core, frames: frames, frameHashes: &hashes)
        #expect(core.frameCount == UInt64(frames))
        #expect(core.audioSampleRate == 44100)

        // Video: the standard 640x400 text screen, with something on it.
        try core.withFramebuffer { fb in
            #expect(fb.width == 640)
            #expect(fb.height == 400)
            #expect(fb.bytesPerRow == 640 * 4)
            var colors = Set<UInt32>()
            var lit = 0
            for y in 0..<fb.height {
                for x in 0..<fb.width {
                    let p = y * fb.bytesPerRow + x * 4
                    let rgb = UInt32(fb.pixels[p]) | UInt32(fb.pixels[p + 1]) << 8 | UInt32(fb.pixels[p + 2]) << 16
                    colors.insert(rgb)
                    if rgb != 0 { lit += 1 }
                }
            }
            #expect(colors.count >= 2, "the screen is uniform")
            #expect(lit > 500, "too few lit pixels: \(lit)")
            #expect(fb.pngData() != nil)
        }
        // The screen changed during boot (memory check, then the boot prompt).
        #expect(Set(hashes).count >= 3)

        // Audio: the core produced the sound of the emulated time.
        let expected = Double(frames) * Self.audioFramesPerVideoFrame
        #expect(abs(Double(audio.audio) - expected) < expected * 0.02,
                "pulled \(audio.audio) audio frames, expected about \(Int(expected))")

        // A pull returns exactly the requested count when enough is queued,
        // and pads with silence otherwise.
        core.run(frames: 10)
        let queued = EmulatorCore.audioAvailable
        #expect(queued >= 4096)
        var buffer = [Int16](repeating: 0x7fff, count: 4096 * 2)
        let got = buffer.withUnsafeMutableBufferPointer {
            EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 4096)
        }
        #expect(got == 4096)
        let rest = EmulatorCore.audioAvailable
        var big = [Int16](repeating: 0x7fff, count: (rest + 100) * 2)
        let got2 = big.withUnsafeMutableBufferPointer {
            EmulatorCore.pullAudio(into: $0.baseAddress!, frames: rest + 100)
        }
        #expect(got2 == rest)
        #expect(big[(rest * 2)...].allSatisfy { $0 == 0 })
    }

    @Test(arguments: CoreKind.allCases) func inputAndResetDoNotCrash(kind: CoreKind) throws {
        let base = try Self.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.makeCore(base: base, kind: kind)
        var hashes: [UInt64] = []
        _ = Self.run(core, frames: 60, frameHashes: &hashes)

        for code: UInt8 in [PC98Key.enter, PC98Key.space, PC98Key.escape, PC98Key.shift, 0x1e, 0x7f] {
            core.keyDown(code)
            core.runFrame()
            core.keyUp(code)
            core.runFrame()
        }
        EmulatorCore.keyDown(PC98Key.control)
        EmulatorCore.mouseMove(dx: 15, dy: -7)
        EmulatorCore.mouseButtons(left: true, right: false)
        core.runFrame()
        EmulatorCore.mouseButtons(left: false, right: false)
        core.releaseAllKeys()
        core.runFrame()

        core.reset()
        _ = Self.run(core, frames: 120, frameHashes: &hashes)
        try core.withFramebuffer { fb in
            #expect(fb.width == 640)
            #expect(fb.height == 400)
        }

        // Settings access
        #expect(EmulatorCore.settingKeys(kind: kind).contains("clk_mult"))
        let multiplier = try #require(core.setting("clk_mult"))
        #expect(UInt32(multiplier) != nil)
        try core.setSetting("BEEP_vol", to: "2")
        #expect(core.setting("BEEP_vol") == "2")
        #expect(core.setting("no-such-key") == nil)
        #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("no-such-key", to: "1") }
        try core.saveSettings()
        let ini = try String(contentsOf: base.appendingPathComponent("np2a.ini"), encoding: .utf8)
        #expect(ini.contains("[\(kind.settingsSection)]\n"))
        #expect(ini.contains("BEEP_vol=2"))
    }

    @Test(arguments: CoreKind.allCases) func stateSaveAndLoadRoundTrips(kind: CoreKind) throws {
        let base = try Self.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.makeCore(base: base, kind: kind)

        // Save during the memory check, while the screen still changes.
        var hashes: [UInt64] = []
        _ = Self.run(core, frames: 50, frameHashes: &hashes)
        let stateURL = base.appendingPathComponent("test.s0")
        try core.saveState(to: stateURL)
        let size = try FileManager.default.attributesOfItem(atPath: stateURL.path)[.size] as? Int ?? 0
        #expect(size > 0)
        #expect(EmulatorCore.machineType(ofStateAt: stateURL) == kind)

        var first: [UInt64] = []
        _ = EmulatorCore.audioAvailable
        _ = Self.run(core, frames: 150, frameHashes: &first)
        #expect(Set(first).count >= 2, "the screen did not change after the save point")

        try core.loadState(from: stateURL)
        var second: [UInt64] = []
        let secondAudio = Self.run(core, frames: 150, frameHashes: &second)
        #expect(first == second)
        // A save leaves the audio stream alone and a load starts it afresh,
        // so the audio is compared between loads (StateSaveSoundTests).
        try core.loadState(from: stateURL)
        var third: [UInt64] = []
        let thirdAudio = Self.run(core, frames: 150, frameHashes: &third)
        #expect(third == first)
        #expect(thirdAudio.audio == secondAudio.audio && thirdAudio.hash == secondAudio.hash)
        #expect(throws: EmulatorError.io) {
            try core.loadState(from: base.appendingPathComponent("missing.s0"))
        }
    }

    @Test(arguments: CoreKind.allCases) func deterministicAcrossRuns(kind: CoreKind) throws {
        func oneRun() throws -> (frames: [UInt64], audio: UInt64) {
            let base = try Self.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try Self.makeCore(base: base, kind: kind)
            var hashes: [UInt64] = []
            let audio = Self.run(core, frames: 300, frameHashes: &hashes)
            return (hashes, audio.hash)
        }
        let a = try oneRun()
        let b = try oneRun()
        #expect(a.frames == b.frames)
        #expect(a.audio == b.audio)
    }

    @Test func secondInstanceIsRejected() throws {
        let base = try Self.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.makeCore(base: base)
        #expect(throws: EmulatorError.invalidState) { _ = try Self.makeCore(base: base) }
        core.runFrame()
    }
}
