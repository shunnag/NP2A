//
// SessionTests.swift: the session's command queue against the real core.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @MainActor
    @Suite struct SessionTests {
        static func configuration(base: URL) -> EmulatorConfiguration {
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            configuration.sampleRate = 44100
            configuration.loadSettings = false
            return configuration
        }

        /// Waits (on the main actor) until condition holds.
        static func eventually(_ timeout: Duration = .seconds(5), _ condition: () -> Bool) async -> Bool {
            let clock = ContinuousClock()
            let deadline = clock.now + timeout
            while !condition() {
                if clock.now >= deadline { return false }
                try? await Task.sleep(for: .milliseconds(10))
            }
            return true
        }

        @Test func startsPausedAndStops() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), audio: nil, paused: true)
            #expect(session.runState == .paused)
            try await Task.sleep(for: .milliseconds(100))
            let frames = try await session.perform { $0.frameCount }
            #expect(frames == 0, "a paused session runs no frames")

            await #expect(throws: EmulatorSessionError.alreadyRunning) {
                try await session.start(configuration: Self.configuration(base: base), audio: nil)
            }
            // A default machine starts without complaints (no phantom SCSI
            // unit errors, see np2a_port_msgbox).
            try await session.runFrames(10)
            try await Task.sleep(for: .milliseconds(100))
            #expect(session.recentMessages.isEmpty, "\(session.recentMessages)")
            await session.stop()
            #expect(session.runState == .stopped)
            await #expect(throws: EmulatorSessionError.notRunning) {
                try await session.reset()
            }
        }

        @Test func commandQueueRoundTrip() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), audio: nil, paused: true)

            // A new disk image, inserted and ejected.
            let floppy = base.appending(path: "new.d88")
            try EmulatorCore.createFloppy(at: floppy, format: .d88_2HD)
            try await session.insertFloppy(drive: 0, url: floppy)
            try await session.runFrames(10)
            #expect(await Self.eventually { session.floppies[0].path != nil })
            #expect(session.floppies[0].url?.lastPathComponent == "new.d88")
            try await session.ejectFloppy(drive: 0)
            #expect(await Self.eventually { session.floppies[0].isEmpty })

            // Errors of the core come back as thrown errors.
            await #expect(throws: EmulatorError.self) {
                try await session.insertFloppy(drive: 7, url: floppy)
            }

            // Reset, then a state round trip: the same frames follow a save
            // and a load of the same state.
            try await session.reset()
            try await session.runFrames(60)
            let state = base.appending(path: "slot.np2s")
            try await session.saveState(to: state)
            try await session.runFrames(20)
            let afterSave = session.frameStore.contentHash()
            let memoryAfterSave = try await session.readMemory(address: 0xa0000, count: 4000)
            try await session.runFrames(100)
            try await session.loadState(from: state)
            try await session.runFrames(20)
            #expect(session.frameStore.contentHash() == afterSave)
            #expect(try await session.readMemory(address: 0xa0000, count: 4000) == memoryAfterSave)

            await session.stop()
        }

        @Test func runsInRealTimeAndFaster() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), audio: nil)
            let start = session.frameCount
            try await Task.sleep(for: .seconds(1.5))
            let normalFrames = try await session.perform { $0.frameCount } - start
            // About 56.4 frames per second; generous bounds for busy hosts.
            #expect((50...100).contains(normalFrames), "\(normalFrames) frames in 1.5 s")
            #expect(await Self.eventually { session.speed > 0 })
            #expect(session.speed > 0.6 && session.speed < 1.4, "speed \(session.speed)")
            #expect(session.framesPerSecond > 35 && session.framesPerSecond < 80)

            session.speedMode = .noWait
            let before = try await session.perform { $0.frameCount }
            try await Task.sleep(for: .seconds(1))
            let fastFrames = try await session.perform { $0.frameCount } - before
            // At least twice real time.
            #expect(fastFrames > 113, "no-wait ran \(fastFrames) frames in 1 s")

            session.pause()
            let pausedAt = try await session.perform { $0.frameCount }
            try await Task.sleep(for: .milliseconds(200))
            #expect(try await session.perform { $0.frameCount } == pausedAt)
            session.resume()
            #expect(session.runState == .running)
            await session.stop()
        }

        @Test func settingsRoundTripThroughIni() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            var configuration = Self.configuration(base: base)
            configuration.loadSettings = true
            configuration.saveSettings = true

            let session = EmulatorSession()
            try await session.start(configuration: configuration, audio: nil, paused: true)
            var settings = MachineSettings(values: try await session.settings(MachineSettings.keys))
            settings.multiplier = 16
            settings.memoryMB = 7
            settings.soundBoardID = 0x06
            settings.fmVolume = 77
            settings.skipLine = true
            settings.lcdMode = 1
            let original = MachineSettings(values: try await session.settings(MachineSettings.keys))
            for change in settings.changes(from: original) {
                try await session.setSetting(change.key, to: change.value)
            }
            try await session.saveSettings()
            await session.stop()

            let ini = try String(contentsOf: base.appending(path: "np2a.ini"), encoding: .utf8)
            #expect(ini.contains("clk_mult=16"))

            let second = EmulatorSession()
            try await second.start(configuration: configuration, audio: nil, paused: true)
            let reloaded = MachineSettings(values: try await second.settings(MachineSettings.keys))
            await second.stop()
            #expect(reloaded == settings)
        }

        @Test func bootsTestFloppyThroughSession() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: image)
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), audio: nil, paused: true)
            try await session.insertFloppy(drive: 0, url: image)
            try await session.runFrames(300)
            let message = TestDisks.defaultMessage
            let memory = try await session.readMemory(address: TestDisks.messageAddress, count: message.utf8.count * 2)
            let codes = stride(from: 0, to: memory.count, by: 2).map { memory[$0] }
            #expect(String(decoding: codes, as: UTF8.self) == message)
            #expect(session.frameStore.sequence > 0)
            #expect(session.frameStore.makeCGImage()?.width == 640)
            await session.stop()
        }
    }
}
