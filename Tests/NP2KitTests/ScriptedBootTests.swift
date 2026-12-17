//
// ScriptedBootTests.swift: scripted keys and audible sound with the
// generated test floppies.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct ScriptedBootTests {
        /// Runs frames while applying a key script, and measures the audio of
        /// the frames from measureFrom on (left channel kept for analysis).
        static func run(_ core: EmulatorCore, frames: Int, keys: KeyScript = KeyScript(events: []),
                        measureFrom: Int = 0) -> (level: AudioLevelMeter.Level, left: [Int16]) {
            var cursor = KeyScript.Cursor(keys)
            var meter = AudioLevelMeter()
            var left: [Int16] = []
            var buffer = [Int16](repeating: 0, count: 4096 * 2)
            for frame in 0..<frames {
                for step in cursor.take(through: core.frameCount) {
                    if step.isDown { core.keyDown(step.code) } else { core.keyUp(step.code) }
                }
                core.runFrame()
                while true {
                    let n = buffer.withUnsafeMutableBufferPointer {
                        EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 4096)
                    }
                    if frame >= measureFrom {
                        meter.add(buffer[0..<(n * 2)], window: 0)
                        left += stride(from: 0, to: n * 2, by: 2).map { buffer[$0] }
                    }
                    if n < 4096 { break }
                }
            }
            return (meter.overall, left)
        }

        /// Frequency of a periodic signal from its crossings of its mean.
        static func frequency(_ samples: [Int16], sampleRate: Double) -> Double {
            guard samples.count > 1 else { return 0 }
            let mean = samples.reduce(0.0) { $0 + Double($1) } / Double(samples.count)
            var crossings = 0
            var above = Double(samples[0]) > mean
            for sample in samples.dropFirst() {
                let now = Double(sample) > mean
                if now != above { crossings += 1 }
                above = now
            }
            return Double(crossings) / 2 / (Double(samples.count) / sampleRate)
        }

        @Test(arguments: CoreKind.allCases) func typedKeysReachTheGuest(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "echo.hdm")
            try TestDisks.writeBootFloppy(to: image)
            let core = try BootTests.makeCore(base: base, kind: kind)
            try core.insertFloppy(drive: 0, url: image)

            // The boot program echoes characters read through INT 18h.
            let keys = try KeyScript("300:N,310:P,320:2,330:A,340:SPACE,350:SHIFT+12,352:1,370:0x1d")
            _ = Self.run(core, frames: 420, keys: keys)
            let echoed = TestDisks.text(fromTextVRAM: try core.readMemory(address: TestDisks.echoAddress, count: 20))
            #expect(echoed == "np2a !a")
        }

        @Test(arguments: CoreKind.allCases) func beeperToneIsAudible(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let silent = base.appending(path: "silent.hdm")
            let tone = base.appending(path: "tone.hdm")
            let divisor = TestDisks.toneDivisor(hz: 1000)
            try TestDisks.writeBootFloppy(to: silent)
            try TestDisks.writeBootFloppy(to: tone, toneDivisor: divisor)

            // Without a disk: the BIOS start-up beep is in the audio.
            var core: EmulatorCore? = try BootTests.makeCore(base: base, kind: kind)
            let startup = Self.run(core!, frames: 300)
            #expect(startup.level.peak > 0.01, "no start-up beep: \(startup.level)")
            core = nil

            // The silent floppy: nothing after the boot.
            core = try BootTests.makeCore(base: base, kind: kind)
            try core!.insertFloppy(drive: 0, url: silent)
            let quiet = Self.run(core!, frames: 900, measureFrom: 600)
            #expect(quiet.level.rms < 0.001, "\(quiet.level)")
            core = nil

            // The tone floppy: a steady beep at PIT clock / divisor.
            core = try BootTests.makeCore(base: base, kind: kind)
            let toneCore = core!
            try toneCore.insertFloppy(drive: 0, url: tone)
            let clock = Double(toneCore.setting("clk_base").flatMap(Int.init) ?? TestDisks.defaultPITClock)
            let loud = Self.run(toneCore, frames: 900, measureFrom: 600)
            #expect(loud.level.rms > 0.02, "\(loud.level)")
            #expect(loud.level.peak > 0.03, "\(loud.level)")
            let expected = clock / Double(divisor)
            let measured = Self.frequency(loud.left, sampleRate: Double(toneCore.audioSampleRate))
            #expect(abs(measured - expected) < expected * 0.05, "tone at \(measured) Hz, expected \(expected) Hz")
        }
    }
}
