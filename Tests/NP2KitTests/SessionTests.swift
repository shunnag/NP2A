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

        @Test(arguments: CoreKind.allCases) func startsPausedAndStops(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
            #expect(session.runState == .paused)
            #expect(session.kind == kind)
            #expect(try await session.perform { $0.kind } == kind)
            try await Task.sleep(for: .milliseconds(100))
            let frames = try await session.perform { $0.frameCount }
            #expect(frames == 0, "a paused session runs no frames")

            for other in CoreKind.allCases {
                await #expect(throws: EmulatorSessionError.alreadyRunning) {
                    try await session.start(configuration: Self.configuration(base: base), kind: other, audio: nil)
                }
            }
            #expect(session.kind == kind)
            // A default machine starts without complaints (including from
            // nonexistent SCSI units).
            try await session.runFrames(10)
            try await Task.sleep(for: .milliseconds(100))
            #expect(session.recentMessages.isEmpty, "\(session.recentMessages)")
            await session.stop()
            #expect(session.runState == .stopped)
            await #expect(throws: EmulatorSessionError.notRunning) {
                try await session.reset()
            }
        }

        @Test func romReportFollowsTheRunningMachine() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            let font = base.appending(path: "font.rom")
            let state = base.appending(path: "before.s0")
            try Data(repeating: 0x24, count: 0x46800).write(to: font)
            for kind in CoreKind.allCases {
                try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
                do {
                    #expect(await Self.eventually { session.romLoadStatus?.loadedSettings == ["FONT_ROM"] })
                    try await session.saveState(to: state)
                    try await session.setSetting("FONT_ROM", to: "false")
                    #expect(session.romLoadStatus?.loadedSettings == ["FONT_ROM"])
                    try await session.reset()
                    #expect(await Self.eventually { session.romLoadStatus?.loadedSettings.isEmpty == true })
                    try await session.loadState(from: state)
                    #expect(await Self.eventually { session.romLoadStatus?.restored == true })
                    try await session.reset()
                    #expect(await Self.eventually { session.romLoadStatus?.restored == false })
                    #expect(session.romLoadStatus?.loadedSettings.isEmpty == true)
                } catch {
                    await session.stop()
                    throw error
                }
                await session.stop()
                #expect(session.romLoadStatus == nil)
                try FileManager.default.removeItem(at: state)
            }
        }

        @Test(arguments: CoreKind.allCases) func slotRestoresDiskAndWriteProtection(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            let preferences = MemoryPreferenceStore()
            let store = BookmarkStore(defaults: preferences, machine: kind)
            let saved = base.appending(path: "slot1.np2s")
            let empty = base.appending(path: "slot2.np2s")
            let first = base.appending(path: "起動用 1.hdm")
            let second = base.appending(path: "交換用 2.hdm")
            try TestDisks.writeBootFloppy(to: first)
            try TestDisks.writeBootFloppy(to: second)
            try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
            do {
                try await store.saveSlot(from: session, to: empty)
                try await store.replaceMount(first, slot: .floppy(0), kind: .floppy, readOnly: true) {
                    try await session.insertFloppy(drive: 0, url: first, readOnly: true)
                }
                try await store.saveSlot(from: session, to: saved)
                try await store.replaceMount(second, slot: .floppy(0), kind: .floppy) {
                    try await session.insertFloppy(drive: 0, url: second)
                }
                store.clearRecents()
                store.endAllAccess()
                let reloaded = BookmarkStore(defaults: preferences, machine: kind)
                defer { reloaded.endAllAccess() }
                _ = reloaded.restoreMounted()
                try await reloaded.loadSlot(into: session, from: saved)
                let disk = try await session.perform { $0.floppyState(drive: 0) }
                #expect(disk.isReady && disk.isReadOnly)
                #expect(disk.url?.lastPathComponent == first.lastPathComponent)
                #expect(reloaded.mountedBookmark(.floppy(0))?.name == first.lastPathComponent)
                #expect(reloaded.mountedBookmark(.floppy(0))?.isWriteProtected == true)
                #expect(reloaded.recents.isEmpty)
                try await reloaded.loadSlot(into: session, from: empty)
                #expect(reloaded.mountedBookmark(.floppy(0)) == nil)
                #expect(try await session.perform { $0.floppyState(drive: 0).isEmpty })
                try await reloaded.replaceMount(second, slot: .floppy(0), kind: .floppy) {
                    try await session.insertFloppy(drive: 0, url: second)
                }
                try FileManager.default.moveItem(at: first, to: base.appending(path: "moved.hdm"))
                await #expect(throws: StateImageUnavailable.self) {
                    try await reloaded.loadSlot(into: session, from: saved)
                }
                #expect(reloaded.mountedBookmark(.floppy(0))?.name == second.lastPathComponent)
                #expect(try await session.perform { $0.floppyState(drive: 0).url?.lastPathComponent } == second.lastPathComponent)
                // A manually replaced state cannot inherit a prior slot's bookmarks.
                try await session.saveState(to: saved)
                try await reloaded.loadSlot(into: session, from: saved)
                #expect(reloaded.mountedBookmark(.floppy(0))?.name == second.lastPathComponent)
                #expect(reloaded.mountedBookmark(.floppy(0))?.isWriteProtected == false)
            } catch {
                store.endAllAccess()
                await session.stop()
                throw error
            }
            await session.stop()
        }

        @Test func cueAndTrackFollowTheDisc() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            let preferences = MemoryPreferenceStore()
            let store = BookmarkStore(defaults: preferences, machine: .pc9821)
            defer { store.endAllAccess() }
            let cue = base.appending(path: "Disc 1.cue")
            let track = base.appending(path: "Disc 1.bin")
            let state = base.appending(path: "slot1.np2s")
            let sheet = "FILE \"Disc 1.bin\" BINARY\r\n  TRACK 01 MODE1/2048\r\n    INDEX 01 00:00:00\r\n"
            try Data(sheet.utf8).write(to: cue)
            try await session.start(configuration: Self.configuration(base: base), kind: .pc9821, audio: nil, paused: true)
            do {
                await #expect(throws: EmulatorError.io) {
                    try await store.replaceMount(cue, slot: .cdrom, kind: .cdrom) { try await session.setCD(url: cue) }
                }
                #expect(store.recents.isEmpty)
                try Data(count: 128 * 2048).write(to: track)
                try await store.replaceMount(cue, slot: .cdrom, kind: .cdrom, cdTrack: track) {
                    try await session.setCD(url: cue)
                }
                #expect(try await session.perform { $0.cdPath } == cue.path)
                #expect(store.mountedBookmark(.cdrom)?.cdTrack != nil)
                #expect(try await store.wouldReplaceMountedImage(track, in: session))
                try await store.saveSlot(from: session, to: state)
                store.endAllAccess()
                let fresh = BookmarkStore(defaults: preferences, machine: .pc9821)
                defer { fresh.endAllAccess() }
                #expect(fresh.restoreMounted()[.cdrom]?.lastPathComponent == cue.lastPathComponent)
                #expect(fresh.rememberedTrack(for: cue)?.lastPathComponent == track.lastPathComponent)
                try await fresh.replaceMount(nil, slot: .cdrom, kind: .cdrom) { try await session.setCD(url: nil) }
                #expect(fresh.mountedBookmark(.cdrom) == nil)
                #expect(try await !fresh.wouldReplaceMountedImage(track, in: session))
                #expect(fresh.rememberedTrack(for: cue)?.lastPathComponent == track.lastPathComponent)
                fresh.clearRecents()
                #expect(fresh.rememberedTrack(for: cue) == nil)
                try await fresh.loadSlot(into: session, from: state)
                #expect(try await session.perform { $0.cdPath } == cue.path)
                #expect(fresh.rememberedTrack(for: cue)?.lastPathComponent == track.lastPathComponent)
                try await fresh.saveSlot(from: session, to: state)
                try await fresh.replaceMount(nil, slot: .cdrom, kind: .cdrom) { try await session.setCD(url: nil) }
                try await fresh.loadSlot(into: session, from: state)
                #expect(fresh.rememberedTrack(for: cue)?.lastPathComponent == track.lastPathComponent)
            } catch {
                await session.stop()
                throw error
            }
            await session.stop()
        }

        @Test(arguments: CoreKind.allCases) func commandQueueRoundTrip(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)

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

        @Test func fastForwardReturnsBeforeFirstInput() async throws {
            let session = EmulatorSession()
            var presses: [SpeedMode] = []
            let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { _, down in
                if down { presses.append(session.speedMode) }
            }
            let input = InputController(keyboard: keyboard)
            input.interactionHandler = { session.resumeOnInput() }
            session.speedMode = .untilInput
            input.focusLost()
            #expect(!keyboard.keyDown(hidUsage: 0xff))
            #expect(session.speedMode == .untilInput)
            #expect(keyboard.keyDown(hidUsage: 0x04))
            #expect(presses == [.normal])
            session.speedMode = .untilInput
            keyboard.keyDown(hidUsage: 0x04) // repeat
            keyboard.keyUp(hidUsage: 0x04)
            #expect(session.speedMode == .untilInput)
            await keyboard.tap(0x1d, holdFor: .zero)
            #expect(presses == [.normal, .normal])
            session.speedMode = .noWait
            keyboard.pressCode(0x1d)
            keyboard.releaseCode(0x1d)
            #expect(presses == [.normal, .normal, .noWait])
            #expect(session.speedMode == .noWait)

            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            session.speedMode = .untilInput
            try await session.start(configuration: Self.configuration(base: base), kind: .pc9821,
                                    audio: nil, paused: true)
            session.resume()
            #expect(await session.pause(atFrame: 120))
            #expect(session.speedMode == .untilInput)
            #expect(EmulatorCore.audioAvailable == 0)
            session.resumeOnInput()
            let skipped = try await session.perform { $0.fastForwardedAudioFrames }
            #expect(skipped > UInt64(EmulatorCore.audioCapacity))
            #expect(EmulatorCore.audioAvailable == 0)
            session.resume()
            #expect(await session.pause(atFrame: 126))
            #expect(EmulatorCore.audioAvailable > 0)
            #expect(EmulatorCore.audioAvailable < EmulatorCore.audioCapacity)
            session.speedMode = .untilInput
            _ = try await session.perform { $0.frameCount }
            #expect(EmulatorCore.audioAvailable == 0)
            await session.stop()
            #expect(session.speedMode == .normal)
        }

        @Test func runsInRealTimeAndFaster() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            // The pacer is the same for both machine types (EmulationThread).
            try await session.start(configuration: Self.configuration(base: base), kind: .pc9821, audio: nil)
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

        /// Resume: the state saved at a quit brings the next launch's machine
        /// back to where it was, with what waited for a reset; it is used once.
        /// A damaged state is dropped and the machine starts afresh, never a
        /// failed launch.
        @Test(arguments: CoreKind.allCases) func resumeAcrossLaunches(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let file = library.resumeFile(kind: kind)
            #expect(!file.exists)
            // Text VRAM and the BIOS work area, which the boot fills in.
            @Sendable func snapshot(_ core: EmulatorCore) throws -> [UInt8] {
                try core.readMemory(address: 0xA0000, count: 0x2000) + core.readMemory(address: 0x400, count: 0x200)
            }
            func launch() async throws -> EmulatorSession {
                let session = EmulatorSession()
                try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
                return session
            }

            let first = try await launch()
            try await first.runFrames(90)
            let saved = try await first.perform(snapshot)
            var tracker = ResetTracker()
            tracker.machineWasReset(settings: ["ExMemory": "3"], images: ["ide0": "/a.hdi"])
            try await file.saveAndStop(first, tracker: tracker)
            #expect(first.runState == .stopped)
            #expect(file.exists && FileManager.default.fileExists(atPath: file.recordURL.path(percentEncoded: false)))
            #expect(!FileManager.default.fileExists(atPath: file.partialURL.path(percentEncoded: false)))
            var record = try #require(try JSONSerialization.jsonObject(with: Data(contentsOf: file.recordURL)) as? [String: Any])
            #expect(record["mode"] as? String == kind.rawValue)
            #expect(Set(record.keys) == ["version", "tracker", "images", "mode"])
            #expect(EmulatorCore.machineType(ofStateAt: file.url) == kind)

            let second = try await launch()
            let fresh = try await second.perform(snapshot)
            #expect(fresh != saved, "a fresh machine already looks like the saved one")
            #expect(await file.load(into: second) == .resumed(tracker))
            #expect(second.runState == .paused, "load keeps the session's run state")
            #expect(try await second.perform(snapshot) == saved)
            #expect(!file.exists, "a state is used once")
            #expect(await file.load(into: second) == .none)
            try await second.runFrames(10)

            // A damaged state: dropped, the machine reset and running.
            try await file.saveAndStop(second, tracker: tracker)
            let data = try Data(contentsOf: file.url)
            try data.prefix(data.count / 3).write(to: file.url)
            let third = try await launch()
            third.resume()
            #expect(await file.load(into: third) == .discarded)
            #expect(!file.exists)
            #expect(third.runState == .running)
            try await third.runFrames(10)
            // Not a state at all.
            try await file.saveAndStop(third, tracker: tracker)
            try Data("not a state".utf8).write(to: file.url)
            let fourth = try await launch()
            #expect(await file.load(into: fourth) == .discarded)
            #expect(!file.exists)
            // An incomplete or missing record cannot establish the machine and disks.
            try await file.saveAndStop(fourth, tracker: tracker)
            record.removeValue(forKey: "mode")
            try JSONSerialization.data(withJSONObject: record).write(to: file.recordURL)
            let fifth = try await launch()
            #expect(await file.load(into: fifth) == .discarded)
            try await file.saveAndStop(fifth, tracker: tracker)
            try FileManager.default.removeItem(at: file.recordURL)
            let sixth = try await launch()
            #expect(await file.load(into: sixth) == .discarded)
            #expect(!file.exists)
            // A quit that did not finish saving (the state is moved into
            // place last) leaves nothing to resume.
            try Data("partial".utf8).write(to: file.partialURL)
            #expect(!file.exists)
            #expect(await file.load(into: sixth) == .none)
            #expect(!FileManager.default.fileExists(atPath: file.partialURL.path(percentEncoded: false)))
            await sixth.stop()
        }

        /// A resume file belongs to one machine type ([D8]): a session of the
        /// other machine type, a record that names the other machine type
        /// or a state of the other core is refused before anything is
        /// loaded or checked, the machine runs on as it was, and the file is
        /// left byte for byte. Saving a session into the other machine
        /// type's file throws and leaves that file too.
        @Test func resumeFileOfTheOtherMachineType() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let file21 = library.resumeFile(kind: .pc9821)
            let file01 = library.resumeFile(kind: .pc9801)
            func launch(_ kind: CoreKind) async throws -> EmulatorSession {
                let session = EmulatorSession()
                try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
                return session
            }
            @Sendable func snapshot(_ core: EmulatorCore) throws -> [UInt8] {
                try core.readMemory(address: 0xA0000, count: 0x2000) + core.readMemory(address: 0x400, count: 0x200)
            }
            func bytes(_ file: ResumeFile) throws -> [Data] {
                [try Data(contentsOf: file.url), try Data(contentsOf: file.recordURL)]
            }
            var tracker = ResetTracker()
            tracker.machineWasReset(settings: ["ExMemory": "3"], images: [:])

            // The PC-9821 machine's file.
            let first = try await launch(.pc9821)
            try await first.runFrames(60)
            try await file21.saveAndStop(first, tracker: tracker)
            let kept21 = try bytes(file21)

            // A PC-9801 session does not take it, nor save over it.
            let second = try await launch(.pc9801)
            try await second.runFrames(30)
            let before = try await second.perform(snapshot)
            #expect(await file21.load(into: second) == .otherMachineType)
            #expect(try await second.perform(snapshot) == before)
            #expect(try await second.perform { $0.frameCount } == 30)
            #expect(second.runState == .paused)
            #expect(try bytes(file21) == kept21)
            #expect(await file01.load(into: second) == .none)
            await #expect(throws: MachineTypeMismatch(expected: .pc9821, found: .pc9801)) {
                try await file21.saveAndStop(second, tracker: tracker)
            }
            #expect(second.runState == .stopped)
            #expect(try bytes(file21) == kept21)

            // The PC-9801 machine's own file, beside it.
            let third = try await launch(.pc9801)
            try await third.runFrames(60)
            try await file01.saveAndStop(third, tracker: tracker)
            let kept01 = try bytes(file01)
            #expect(try bytes(file21) == kept21)

            // A record or a state of the other machine type in the PC-9821
            // machine's file (a copy put there): refused, left as it is.
            let fourth = try await launch(.pc9821)
            try await fourth.runFrames(30)
            let fourthBefore = try await fourth.perform(snapshot)
            try kept01[1].write(to: file21.recordURL)
            #expect(await file21.load(into: fourth) == .otherMachineType)
            #expect(try bytes(file21) == [kept21[0], kept01[1]])
            try kept21[1].write(to: file21.recordURL)
            try kept01[0].write(to: file21.url)
            #expect(await file21.load(into: fourth) == .otherMachineType)
            #expect(try bytes(file21) == [kept01[0], kept21[1]])
            #expect(try await fourth.perform(snapshot) == fourthBefore)
            #expect(try await fourth.perform { $0.frameCount } == 30)

            // Each machine type resumes its own.
            try kept21[0].write(to: file21.url)
            #expect(await file21.load(into: fourth) == .resumed(tracker))
            #expect(!file21.exists)
            await fourth.stop()
            let fifth = try await launch(.pc9801)
            #expect(await file01.load(into: fifth) == .resumed(tracker))
            #expect(!file01.exists)
            await fifth.stop()
        }

        /// A state is loaded only over the very images it was saved with:
        /// each in the same drive, at the same path, with the size and
        /// modification time it had when NP2A stopped. An image written,
        /// replaced (even by a file of the same size, or with the same
        /// modification time) or gone, or a drive that holds an image it did
        /// not, drops the state unloaded.
        @Test(arguments: CoreKind.allCases) func resumeChecksTheDiskImages(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let file = library.resumeFile(kind: kind)
            let disk = base.appending(path: "disk.hdi")
            let floppy = base.appending(path: "boot.hdm")
            try EmulatorCore.createHardDisk(at: disk, format: .hdi, sizeMB: 5)
            try TestDisks.writeBootFloppy(to: floppy)
            let ide0 = ResumeFile.ImageSlot.hardDisk(.ide(0))
            /// A launch with the disk on IDE 0 and, unless left out, the
            /// floppy in drive 1, paused (as AppModel starts it to resume).
            func launch(floppy withFloppy: Bool = true) async throws -> EmulatorSession {
                let session = EmulatorSession()
                try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
                if FileManager.default.fileExists(atPath: disk.path(percentEncoded: false)) {
                    try await session.setHardDisk(.ide(0), url: disk)
                }
                try await session.reset()
                if withFloppy {
                    try await session.insertFloppy(drive: 0, url: floppy)
                }
                return session
            }
            func run(_ session: EmulatorSession) async throws {
                session.resume()
                try await session.runFrames(60)
            }
            func kinds(_ outcome: ResumeFile.Outcome) -> [ResumeFile.ImageChange.Kind] {
                if case .imagesChanged(let changes) = outcome { return changes.map(\.kind) }
                return []
            }

            // The same images: resumed, with them in the drives.
            let first = try await launch()
            try await run(first)
            let images = try await first.perform { try $0.imagesInUse() }
            #expect(images.map(\.unit).sorted() == ["fdd0", "ide0"], "\(images)")
            #expect(images.first { $0.unit == "ide0" }?.kind == "hdd")
            try await file.saveAndStop(first, tracker: ResetTracker())
            let records = images.compactMap(ResumeFile.ImageRecord.init)
            let resolved = images.map {
                EmulatorCore.ImageInUse(unit: $0.unit, kind: $0.kind,
                                        path: URL(fileURLWithPath: $0.path).standardizedFileURL.path)
            }
            #expect(ResumeFile.changes(recorded: records, current: resolved).isEmpty)
            let second = try await launch()
            #expect(await file.load(into: second) == .resumed(ResetTracker()))
            #expect(try await second.perform { try $0.imagesInUse() } == images)
            try await run(second)

            // The disk written after the quit (same size, later time).
            try await file.saveAndStop(second, tracker: ResetTracker())
            let handle = try FileHandle(forWritingTo: disk)
            try handle.seek(toOffset: 4096)
            try handle.write(contentsOf: Data([0x55, 0xaa]))
            try handle.close()
            let third = try await launch()
            let modified = await file.load(into: third)
            #expect(kinds(modified) == [.modified], "\(modified)")
            if case .imagesChanged(let changes) = modified {
                #expect(changes.first?.slot == ide0)
                #expect(changes.first.map { URL(fileURLWithPath: $0.path).lastPathComponent } == "disk.hdi")
            }
            #expect(!file.exists)

            // Replaced by another file of the same size (a later time).
            try await run(third)
            try await file.saveAndStop(third, tracker: ResetTracker())
            let other = base.appending(path: "other.hdi")
            try EmulatorCore.createHardDisk(at: other, format: .hdi, sizeMB: 5)
            #expect(try Data(contentsOf: other).count == Data(contentsOf: disk).count)
            _ = try FileManager.default.replaceItemAt(disk, withItemAt: other)
            let fourth = try await launch()
            #expect(kinds(await file.load(into: fourth)) == [.modified])

            // Replaced by a file of the same size and modification time (a
            // copy put back, say): another file on the same volume.
            try await run(fourth)
            try await file.saveAndStop(fourth, tracker: ResetTracker())
            var info = stat()
            #expect(stat(disk.path(percentEncoded: false), &info) == 0)
            let copy = base.appending(path: "copy.hdi")
            try FileManager.default.copyItem(at: disk, to: copy)
            var times = [info.st_atimespec, info.st_mtimespec]
            #expect(utimensat(AT_FDCWD, copy.path(percentEncoded: false), &times, 0) == 0)
            try FileManager.default.removeItem(at: disk)
            try FileManager.default.moveItem(at: copy, to: disk)
            let fifth = try await launch()
            #expect(kinds(await file.load(into: fifth)) == [.modified])

            // A drive that holds an image it did not hold.
            try await run(fifth)
            try await fifth.ejectFloppy(drive: 0)
            try await file.saveAndStop(fifth, tracker: ResetTracker())
            let sixth = try await launch()
            let added = await file.load(into: sixth)
            #expect(kinds(added) == [.added])
            if case .imagesChanged(let changes) = added {
                #expect(changes.first?.slot == .floppy(0))
            }

            // An image gone.
            try await run(sixth)
            try await file.saveAndStop(sixth, tracker: ResetTracker())
            try FileManager.default.removeItem(at: disk)
            let seventh = try await launch()
            let missing = await file.load(into: seventh)
            #expect(kinds(missing) == [.missing])
            if case .imagesChanged(let changes) = missing {
                #expect(changes.first?.slot == ide0)
            }
            #expect(!file.exists)
            await seventh.stop()
        }

        @Test(arguments: CoreKind.allCases) func settingsRoundTripThroughIni(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            var configuration = Self.configuration(base: base)
            configuration.loadSettings = true
            configuration.saveSettings = true

            let keys = CoreCatalog(kind).machineSettingsKeys
            let session = EmulatorSession()
            try await session.start(configuration: configuration, kind: kind, audio: nil, paused: true)
            var settings = MachineSettings(values: try await session.settings(keys), kind: kind)
            settings.multiplier = 16
            settings.memoryMB = 7
            settings.soundBoardID = 0x06
            settings.fmVolume = 77
            settings.skipLine = true
            settings.lcdMode = 1
            let original = MachineSettings(values: try await session.settings(keys), kind: kind)
            for change in settings.changes(from: original) {
                try await session.setSetting(change.key, to: change.value)
            }
            try await session.saveSettings()
            await session.stop()

            let ini = try String(contentsOf: base.appending(path: "np2a.ini"), encoding: .utf8)
            #expect(ini.contains("clk_mult=16"))
            #expect(ini.hasPrefix("[\(kind.settingsSection)]\n"))
            #expect(SettingsFile.machineTypes(in: ini) == [kind])

            let second = EmulatorSession()
            try await second.start(configuration: configuration, kind: kind, audio: nil, paused: true)
            let reloaded = MachineSettings(values: try await second.settings(keys), kind: kind)
            await second.stop()
            #expect(reloaded == settings)
        }

        @Test(arguments: CoreKind.allCases) func bootsTestFloppyThroughSession(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let image = base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: image)
            let session = EmulatorSession()
            try await session.start(configuration: Self.configuration(base: base), kind: kind, audio: nil, paused: true)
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
