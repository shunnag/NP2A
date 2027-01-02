//
// AudioRateTests.swift: sample rates, and what a reset applies.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AVFAudio
import Foundation
import NP2AudioRender
import Testing
@testable import NP2Kit

extension BootTests {
    /// The sound at every sample rate the Settings window offers, chosen at
    /// launch or changed while the machine runs, and the other settings and
    /// ROM-folder files that a reset must apply as a relaunch would.
    @MainActor
    @Suite struct AudioRateTests {
        /// Run the app's actual source node without a device. At launch one
        /// video frame's audio cannot feed several closely spaced callbacks.
        /// Once playback begins, consume even the tail below the threshold.
        @Test(arguments: CoreKind.allCases)
        func outputPrimesOnce(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: 44_100), kind: kind)
            let format = try #require(AVAudioFormat(standardFormatWithSampleRate: 44_100, channels: 2))
            let engine = AVAudioEngine()
            NP2AAudioRenderResetStats()
            NP2AAudioRenderSetLatencyLimit(6615, 2205)
            let source = NP2AMakeAudioSourceNode(format)
            engine.attach(source)
            try engine.connectNode(source, to: engine.mainMixerNode, format: format)
            try engine.enableManualRenderingMode(.offline, format: format, maximumFrameCount: 256)
            let output = try #require(AVAudioPCMBuffer(pcmFormat: format, frameCapacity: 256))
            try engine.start()
            defer { engine.stop() }
            func render() throws {
                let status = try engine.renderOffline(256, to: output)
                #expect(status == .success)
            }
            Self.drain()
            // A reset discards queued audio. A silent callback during
            // priming must still free the ring for the new producer.
            core.run(frames: 60)
            #expect(EmulatorCore.audioAvailable == EmulatorCore.audioCapacity)
            core.reset()
            try render()
            #expect(NP2AAudioRenderGetStats().pulledFrames == 0)
            core.run(frames: 1)
            let first = EmulatorCore.audioAvailable
            try #require(first > 0 && first < 2205)
            try render()
            #expect(EmulatorCore.audioAvailable == first)
            #expect(NP2AAudioRenderGetStats().pulledFrames == 0)
            core.run(frames: 3)
            let ready = EmulatorCore.audioAvailable
            try #require(ready >= 2205)
            for _ in 0..<(ready / 256) { try render() }
            let stats = NP2AAudioRenderGetStats()
            #expect(EmulatorCore.audioAvailable == ready % 256)
            #expect(stats.pulledFrames == UInt64(ready / 256 * 256))
            #expect(stats.underruns == 0 && stats.underrunFrames == 0 && stats.droppedFrames == 0)

            // Reconfigure the running callback. A disabled maximum leaves
            // the queue intact even when the target exceeds its capacity.
            defer { NP2AAudioRenderSetLatencyLimit(6615, 2205) }
            core.run(frames: 4)
            let queued = EmulatorCore.audioAvailable
            try #require(queued > 1280)
            NP2AAudioRenderSetLatencyLimit(0, .max)
            try render()
            #expect(EmulatorCore.audioAvailable == queued - 256)
            #expect(NP2AAudioRenderGetStats().droppedFrames == 0)

            // Clamp before publishing the pair. At exactly the maximum
            // there is no trim. Going one frame over trims to the target.
            NP2AAudioRenderSetLatencyLimit(1024, .max)
            try render()
            let skipped = UInt64(queued - 256 - 1024)
            #expect(EmulatorCore.audioAvailable == 768)
            #expect(NP2AAudioRenderGetStats().droppedFrames == skipped)
            NP2AAudioRenderSetLatencyLimit(768, 256)
            try render()
            #expect(EmulatorCore.audioAvailable == 512)
            #expect(NP2AAudioRenderGetStats().droppedFrames == skipped)
            NP2AAudioRenderSetLatencyLimit(511, 384)
            var trims = AudioDropTrace()
            func observe(_ tick: UInt64) {
                let stats = NP2AAudioRenderGetStats()
                trims.record(frame: tick, end: tick*10, rendered: stats.renderedFrames,
                             dropped: stats.droppedFrames, queued: EmulatorCore.audioAvailable, target: 384)
            }
            observe(1)
            try render()
            observe(2)
            #expect(EmulatorCore.audioAvailable == 128)
            #expect(NP2AAudioRenderGetStats().droppedFrames == skipped + 128)
            #expect(NP2AAudioRenderGetStats().underruns == 0)
            // With half a callback queued, pad 128 frames and then 256.
            try render()
            #expect(NP2AAudioRenderGetStats().underrunFrames == 128)
            try render()
            let starved = NP2AAudioRenderGetStats()
            #expect(starved.underruns == 2 && starved.underrunFrames == 384)
            #expect(starved.droppedFrames == skipped + 128)
            observe(3)
            #expect(trims.events.count == 1)
            let trim = try #require(trims.events.first)
            #expect(trim.dropped == 128 && trim.previousQueued == 512 && trim.queued == 128)
            #expect(trim.frame == 2 && trim.unchanged == 0)

            // Neither intentional silence nor priming after a speed change
            // is missing audio, even though the earlier stream was playing.
            do {
                core.setAudioFastForward(true)
                defer { core.setAudioFastForward(false) }
                try render()
            }
            try render()
            #expect(NP2AAudioRenderGetStats().underrunFrames == 384)
            NP2AAudioRenderResetStats()
            #expect(NP2AAudioRenderGetStats().underrunFrames == 0)
        }

        /// A test tone and the frequency it should have.
        struct Tone: Sendable, CustomStringConvertible {
            var name: String
            var toneDivisor: UInt16?
            var opnaWrites: [TestDisks.OPNAWrite] = []
            var hz: Double
            var description: String { name }

            static let beeper = Tone(name: "beeper", toneDivisor: TestDisks.toneDivisor(hz: 1000),
                                     hz: Double(TestDisks.defaultPITClock) / Double(TestDisks.toneDivisor(hz: 1000)))
            static let ssg = Tone(name: "SSG", opnaWrites: TestDisks.ssgTone(period: 125),
                                  hz: TestDisks.ssgFrequency(period: 125))
            static let fm = Tone(name: "FM", opnaWrites: TestDisks.fmTone(fnum: 0x49d, block: 5),
                                 hz: TestDisks.fmFrequency(fnum: 0x49d, block: 5))
            static let all = [beeper, ssg, fm]

            func writeFloppy(in base: URL) throws -> URL {
                let url = base.appending(path: "\(name).hdm")
                try TestDisks.writeBootFloppy(to: url, toneDivisor: toneDivisor, opnaWrites: opnaWrites)
                return url
            }
        }

        /// Audio pulled frame by frame, with the emulated time.
        struct Capture {
            var rate: Int
            /// Interleaved stereo samples.
            var samples: [Int16] = []
            /// Stereo frames pulled up to the end of each video frame.
            var pulled: [Int] = []
            /// Emulated time at the end of each video frame, in nanoseconds.
            var times: [UInt64] = []

            /// Output frames per emulated second between the ends of video
            /// frames a and b.
            func framesPerSecond(from a: Int, to b: Int) -> Double {
                Double(pulled[b] - pulled[a]) / (Double(times[b] - times[a]) / 1e9)
            }

            /// Frequency of the tone in the audio of video frames a...b.
            func frequency(from a: Int, to b: Int) -> Double? {
                AudioRateTests.frequency(samples[(pulled[a] * 2)..<(pulled[b] * 2)], sampleRate: rate)
            }
        }

        /// Video frames after a launch or reset by which the test floppy's
        /// tone has started (it starts after about 4.3 s, 243 frames).
        static let toneFrom = 280
        static let framesToRun = 400

        static func configuration(base: URL, rate: UInt32) -> EmulatorConfiguration {
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            configuration.sampleRate = rate
            configuration.loadSettings = false
            return configuration
        }

        /// Takes whatever the audio queue holds.
        static func drain() {
            var buffer = [Int16](repeating: 0, count: 8192 * 2)
            while buffer.withUnsafeMutableBufferPointer({ EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 8192) }) > 0 {}
        }

        /// Runs frames, pulling the audio after each one as a device would.
        static func capture(_ core: EmulatorCore, frames: Int) -> Capture {
            var capture = Capture(rate: core.audioSampleRate)
            var buffer = [Int16](repeating: 0, count: 8192 * 2)
            var total = 0
            for _ in 0..<frames {
                core.runFrame()
                while true {
                    let n = buffer.withUnsafeMutableBufferPointer {
                        EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 8192)
                    }
                    capture.samples += buffer[0..<(n * 2)]
                    total += n
                    if n < 8192 { break }
                }
                capture.pulled.append(total)
                capture.times.append(core.emulatedTimeNanoseconds)
            }
            return capture
        }

        /// Frequency of the periodic signal in the left channel of
        /// interleaved stereo samples: rising zero crossings around the mean,
        /// with hysteresis, interpolated between samples. nil when silent.
        nonisolated static func frequency(_ samples: ArraySlice<Int16>, sampleRate: Int) -> Double? {
            var left: [Double] = []
            left.reserveCapacity(samples.count / 2)
            var i = samples.startIndex
            while i < samples.endIndex {
                left.append(Double(samples[i]))
                i += 2
            }
            guard left.count > 100 else { return nil }
            let mean = left.reduce(0, +) / Double(left.count)
            let x = left.map { $0 - mean }
            let amplitude = x.map(abs).max() ?? 0
            guard amplitude > 64 else { return nil }
            let threshold = 0.2 * amplitude
            var crossings: [Double] = []
            var armed = false
            for i in 1..<x.count {
                if x[i] < -threshold { armed = true }
                if armed, x[i - 1] < 0, x[i] >= 0 {
                    crossings.append(Double(i - 1) + -x[i - 1] / (x[i] - x[i - 1]))
                    armed = false
                }
            }
            guard crossings.count > 2, let first = crossings.first, let last = crossings.last else { return nil }
            return Double(crossings.count - 1) / (last - first) * Double(sampleRate)
        }

        /// Checks the rate, the amount of audio and the pitch of a capture
        /// of the tone, from a launch or reset.
        static func expectSound(_ capture: Capture, rate: UInt32, tone: Tone, _ context: String) {
            let fps = capture.framesPerSecond(from: 20, to: capture.pulled.count - 1)
            #expect(abs(fps / Double(rate) - 1) < 0.005,
                    "\(context): \(fps) frames per emulated second at \(rate) Hz")
            let hz = capture.frequency(from: toneFrom, to: capture.pulled.count - 1)
            #expect(hz.map { abs($0 / tone.hz - 1) < 0.01 } == true,
                    "\(context): \(tone) at \(hz.map { String(format: "%.2f", $0) } ?? "silence") Hz, expected \(tone.hz)")
        }

        @Test(arguments: MachineSettings.sampleRateChoices, CoreKind.allCases)
        func soundAtLaunchRate(rate: UInt32, kind: CoreKind) throws {
            for tone in Tone.all {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let floppy = try tone.writeFloppy(in: base)
                let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: rate), kind: kind)
                #expect(core.audioSampleRate == Int(rate))
                try core.insertFloppy(drive: 0, url: floppy)
                let capture = Self.capture(core, frames: Self.framesToRun)
                Self.expectSound(capture, rate: rate, tone: tone, "launched at \(rate) Hz")
            }
        }

        /// The user's case: the sample rate changed while the machine runs
        /// takes effect at the reset, for every sound generator.
        @Test func rateChangeTakesEffectAtReset() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let floppies = try Tone.all.map { ($0, try $0.writeFloppy(in: base)) }
            let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: 44100))
            core.run(frames: 30)
            // Every offered rate, ending back at the launch rate.
            for rate in MachineSettings.sampleRateChoices.filter({ $0 != 44100 }) + [44100] {
                try core.setSetting("SampleHz", to: String(rate))
                #expect(core.setting("SampleHz") == String(rate))
                // Not before the reset.
                #expect(core.audioSampleRate != Int(rate) || rate == 44100)
                for (tone, floppy) in floppies {
                    core.reset()
                    #expect(core.audioSampleRate == Int(rate))
                    // Audio queued before the reset (at the first one, the
                    // 30 frames above) is dropped.
                    #expect(EmulatorCore.audioAvailable == 0)
                    try core.insertFloppy(drive: 0, url: floppy)
                    Self.drain()
                    let capture = Self.capture(core, frames: Self.framesToRun)
                    Self.expectSound(capture, rate: rate, tone: tone, "changed to \(rate) Hz and reset")
                }
            }
        }

        /// A state saved at another sample rate keeps its pitch: fmgen's state
        /// records hold the rate the chip synthesised for, and the beeper's
        /// saved tone step was derived from the rate.
        @Test(arguments: CoreKind.allCases) func stateFromAnotherRateKeepsPitch(kind: CoreKind) throws {
            for tone in Tone.all {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let floppy = try tone.writeFloppy(in: base)
                let state = base.appending(path: "tone.np2s")
                do {
                    let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: 44100), kind: kind)
                    try core.insertFloppy(drive: 0, url: floppy)
                    let before = Self.capture(core, frames: Self.toneFrom + 20)
                    #expect(before.frequency(from: Self.toneFrom, to: Self.toneFrom + 19).map { abs($0 / tone.hz - 1) < 0.01 } == true)
                    try core.saveState(to: state)
                }
                let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: 48000), kind: kind)
                try core.loadState(from: state)
                Self.drain()
                let capture = Self.capture(core, frames: 150)
                #expect(capture.rate == 48000)
                let hz = capture.frequency(from: 10, to: 149)
                #expect(hz.map { abs($0 / tone.hz - 1) < 0.01 } == true,
                        "\(tone) from a 44100 Hz state at 48000 Hz: \(hz.map { String(format: "%.2f", $0) } ?? "silence") Hz, expected \(tone.hz)")
            }
        }

        /// Both cores and the Settings window offer exactly the same rates.
        @Test func offeredSampleRates() {
            #expect(MachineSettings.sampleRateChoices == [11_025, 22_050, 44_100, 48_000, 88_200, 96_000])
            for kind in CoreKind.allCases {
                #expect(MachineSettings.sampleRateChoices == EmulatorCore.settingInfo("SampleHz", kind: kind)?.choices.map(UInt32.init))
            }
        }

        @Test(arguments: CoreKind.allCases) func invalidSampleRateIsRejected(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            do {
                let core = try EmulatorCore(configuration: Self.configuration(base: base, rate: 44100), kind: kind)
                #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("SampleHz", to: "12345") }
                #expect(core.setting("SampleHz") == "44100")
                core.reset()
                #expect(core.audioSampleRate == 44100)
            }
            // A hand-edited np2a.ini: the core starts at 44100 Hz instead of
            // without sound.
            try "[\(kind.settingsSection)]\nSampleHz=12345\n".write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            #expect(core.audioSampleRate == 44100)
            #expect(core.setting("SampleHz") == "44100")
        }

        /// The session's audio output and pacing target follow the core's
        /// rate across resets. Without an audio device (the output fails to
        /// start) only the core and the target are checked.
        @Test func sessionAudioFollowsTheCoreRate() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            let runningBefore = AudioOutput.runningCount
            try await session.start(configuration: Self.configuration(base: base, rate: 44100), kind: .pc9821,
                                    audio: AudioOutput.Options(isMuted: true))
            let running = AudioOutput.runningCount
            #expect(running == runningBefore + (session.audio == nil ? 0 : 1))
            func check(_ rate: Int) async throws {
                let coreRate = try await session.perform { $0.audioSampleRate }
                #expect(coreRate == rate)
                if let audio = session.audio {
                    #expect(audio.sampleRate == coreRate)
                    #expect(audio.isRunning)
                    #expect(session.audioTargetFrames == audio.targetQueuedFrames)
                    #expect(audio.targetQueuedFrames == Int(Double(rate) * audio.options.targetLatency))
                } else {
                    #expect(session.audioError != nil, "no audio output and no error")
                    #expect(session.audioTargetFrames == 0)
                }
            }
            try await check(44100)
            let volume: Float = 0.25
            session.audio?.volume = volume
            for rate in [48000, 22050, 96000] {
                try await session.setSetting("SampleHz", to: String(rate))
                try await session.reset()
                try await check(rate)
                if let audio = session.audio {
                    #expect(audio.volume == volume, "the new output keeps the volume")
                    #expect(audio.isMuted)
                }
            }
            // A reset without a change keeps the rate.
            try await session.reset()
            try await check(96000)
            // Two resets at once (Reset clicked twice) leave one output, with
            // the volume and mute of the one before.
            async let first: Void = session.reset()
            async let second: Void = session.reset()
            _ = try await (first, second)
            try await check(96000)
            #expect(AudioOutput.runningCount == running)
            if let audio = session.audio {
                #expect(audio.volume == volume)
                #expect(audio.isMuted)
            }
            await session.stop()
            #expect(session.audio == nil)
            #expect(AudioOutput.runningCount == runningBefore)
        }

        /// Volume and mute set while a reset is in flight (its audio output
        /// stopped, the core not done yet) reach the output it starts.
        @Test func volumeSetDuringResetReachesTheNewOutput() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let session = EmulatorSession()
            // Volume 0 and then muted: silent throughout.
            try await session.start(configuration: Self.configuration(base: base, rate: 44100), kind: .pc9821,
                                    audio: AudioOutput.Options(volume: 0, isMuted: false))
            // Hold the emulation thread so that the reset waits for it.
            let held = DispatchSemaphore(value: 0)
            let release = DispatchSemaphore(value: 0)
            let blocker = Task { try await session.perform { _ in held.signal(); release.wait() } }
            await withCheckedContinuation { continuation in
                DispatchQueue.global().async {
                    held.wait()
                    continuation.resume()
                }
            }
            let hadOutput = session.audio != nil
            let reset = Task { try await session.reset() }
            // Let the reset run up to its wait for the core: it stops the
            // output first.
            var yields = 0
            repeat {
                await Task.yield()
                yields += 1
            } while session.audio != nil && yields < 1000
            if hadOutput {
                #expect(session.audio == nil, "the reset has not stopped the output")
            }
            session.setAudioVolume(0.3)
            session.setAudioMuted(true)
            release.signal()
            try await reset.value
            try await blocker.value
            #expect(session.pendingAudioOptions?.volume == 0.3)
            #expect(session.pendingAudioOptions?.isMuted == true)
            if let audio = session.audio {
                #expect(audio.volume == 0.3, "the new output lost the volume set during the reset")
                #expect(audio.isMuted, "the new output lost the mute set during the reset")
            } else {
                #expect(!hadOutput, "the reset started no output")
            }
            // Set while no reset runs: the live output and the next one.
            session.setAudioVolume(1.5)
            #expect(session.pendingAudioOptions?.volume == 1)
            #expect(session.audio.map { $0.volume == 1 } ?? true)
            await session.stop()
        }

        /// Files the core reads from the ROM folder: a reset picks up a
        /// font.rom that was added or replaced, and shows the same screen as
        /// a launch with that file. Each BIOS switch gates only its own
        /// images. The old font.tmp is neither required nor reused.
        @Test(arguments: CoreKind.allCases) func resetReadsROMFolderFiles(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let floppy = base.appending(path: "boot.hdm")
            try TestDisks.writeBootFloppy(to: floppy)
            let fontROM = base.appending(path: "font.rom")
            // A V98-format font ROM (0x46800 bytes) whose 8x16 characters
            // (0x800...0x17FF) are a pattern: the message shows it.
            func writeFont(_ pattern: UInt8) throws {
                var data = Data(count: 0x46800)
                data.replaceSubrange(0x800..<0x1800, with: [UInt8](repeating: pattern, count: 0x1000))
                try data.write(to: fontROM)
            }
            func boot(_ core: EmulatorCore) throws -> UInt64 {
                try core.insertFloppy(drive: 0, url: floppy)
                core.run(frames: 330)
                let message = TestDisks.defaultMessage
                let vram = try core.readMemory(address: TestDisks.messageAddress, count: message.utf8.count * 2)
                #expect(TestDisks.text(fromTextVRAM: vram) == message)
                return try core.withFramebuffer { $0.contentHash() }
            }

            var afterReset: UInt64 = 0
            var withoutFont: UInt64 = 0
            do {
                let core = try BootTests.makeCore(base: base, kind: kind)
                withoutFont = try boot(core)
                #expect(core.romLoadStatus.loadedSettings.isEmpty)

                let cache = base.appending(path: "font.tmp")
                #expect(!FileManager.default.fileExists(atPath: cache.path))
                let oldCache = Data([0xde, 0xad, 0xbe, 0xef])
                try oldCache.write(to: cache)
                try writeFont(0xff)
                core.reset()
                afterReset = try boot(core)
                #expect(core.romLoadStatus.loadedSettings == ["FONT_ROM"])
                #expect(afterReset != withoutFont, "the reset did not pick up the new font.rom")

                try writeFont(0xaa)
                core.reset()
                let replaced = try boot(core)
                #expect(replaced != afterReset, "the reset did not pick up the replaced font.rom")

                try core.setSetting("fontfile", to: fontROM.path)
                try core.setSetting("FONT_ROM", to: "false")
                #expect(core.romLoadStatus.loadedSettings == ["FONT_ROM"])
                core.reset()
                #expect(core.romLoadStatus.loadedSettings.isEmpty)
                #expect(try boot(core) == withoutFont)
                #expect(core.setting("fontfile") == fontROM.path)
                #expect(try Data(contentsOf: cache) == oldCache)
                try core.setSetting("FONT_ROM", to: "true")
                core.reset()
                #expect(core.romLoadStatus.loadedSettings == ["FONT_ROM"])
                #expect(try boot(core) == replaced)

                // bios.rom (0x18000 bytes at E8000h) and sound.rom (the
                // PC-9801-86 board's 0x4000 bytes at CC000h), added after the
                // launch. Checked right after the reset: no frame runs on
                // this made-up BIOS.
                let bios = Data((0..<0x18000).map { UInt8(truncatingIfNeeded: $0 &* 7 &+ 3) })
                let sound = Data((0..<0x4000).map { UInt8(truncatingIfNeeded: $0 &* 5 &+ 1) })
                try bios.write(to: base.appending(path: "bios.rom"))
                try sound.write(to: base.appending(path: "sound.rom"))
                let system = Array(bios.prefix(64)), board = Array(sound.prefix(64))
                core.reset()
                #expect(try core.readMemory(address: 0xe8000, count: 64) != system)
                #expect(try core.readMemory(address: 0xcc000, count: 64) == board)
                try core.setSetting("USE_BIOS", to: "true")
                try core.setSetting("SND_ROM", to: "false")
                core.reset()
                #expect(try core.readMemory(address: 0xe8000, count: 64) == system)
                #expect(try core.readMemory(address: 0xcc000, count: 64) != board)

                let preferred = Data(repeating: 0x4f, count: 0x4000)
                let specific = base.appending(path: "sound86.rom")
                try preferred.write(to: specific)
                try core.setSetting("USE_BIOS", to: "false")
                try core.setSetting("SND_ROM", to: "true")
                core.reset()
                #expect(try core.readMemory(address: 0xe8000, count: 64) != system)
                #expect(try core.readMemory(address: 0xcc000, count: 64) == Array(preferred.prefix(64)))
                try core.setSetting("SND_ROM", to: "false")
                core.reset()
                #expect(try core.readMemory(address: 0xcc000, count: 64) != Array(preferred.prefix(64)))
                try FileManager.default.removeItem(at: specific)
                try FileManager.default.removeItem(at: base.appending(path: "bios.rom"))
                try FileManager.default.removeItem(at: base.appending(path: "sound.rom"))
                try writeFont(0xff)
                core.reset()
            }
            var removed: UInt64 = 0
            do {
                // A launch with the same files shows the same screen.
                let core = try BootTests.makeCore(base: base, kind: kind)
                #expect(try boot(core) == afterReset, "a reset and a launch with the same font.rom differ")
                // The reset goes back to the built-in font as a launch would.
                try FileManager.default.removeItem(at: fontROM)
                core.reset()
                removed = try boot(core)
                #expect(removed != afterReset, "the reset kept the removed font.rom")
                #expect(removed == withoutFont, "the reset after removing font.rom differs from the first launch without it")
            }
            let core = try BootTests.makeCore(base: base, kind: kind)
            #expect(try boot(core) == removed, "a reset and a launch without font.rom differ")
        }

        /// A 16-bit mono PCM WAV file of samples at rate.
        nonisolated static func wavFile(_ samples: [Int16], rate: Int) -> Data {
            var data = Data()
            func append(_ text: String) { data.append(contentsOf: Array(text.utf8)) }
            func append32(_ value: Int) { withUnsafeBytes(of: UInt32(value).littleEndian) { data.append(contentsOf: $0) } }
            func append16(_ value: Int) { withUnsafeBytes(of: UInt16(value).littleEndian) { data.append(contentsOf: $0) } }
            append("RIFF")
            append32(36 + samples.count * 2)
            append("WAVE")
            append("fmt ")
            append32(16)
            append16(1)             // PCM
            append16(1)             // mono
            append32(rate)
            append32(rate * 2)      // bytes per second
            append16(2)             // block align
            append16(16)            // bits per sample
            append("data")
            append32(samples.count * 2)
            for sample in samples {
                withUnsafeBytes(of: sample.littleEndian) { data.append(contentsOf: $0) }
            }
            return data
        }

        /// The rhythm samples a reset loads: 2608_bd.wav replaced in the ROM
        /// folder takes effect at the reset, the same as at a launch, with
        /// fmgen's rhythm generator (when the build has fmgen) and with
        /// NP2's external WAV rhythm player (the default with ymfm-fix).
        @Test(arguments: [true, false])
        func resetReadsRhythmSamples(fmgen: Bool) throws {
            guard !fmgen || EmulatorCore.hasFeature(.fmgen, kind: .pc9821) else { return }
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            try "[NP2A]\nUSEFMGEN=\(fmgen ? "true" : "false")\n"
                .write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            // The floppy keys the bass drum on at full level, both sides.
            let floppy = base.appending(path: "rhythm.hdm")
            try TestDisks.writeBootFloppy(to: floppy, opnaWrites: [
                TestDisks.OPNAWrite(0x11, 0x3f),    // rhythm total level: maximum
                TestDisks.OPNAWrite(0x18, 0xdf),    // bass drum: left and right, maximum
                TestDisks.OPNAWrite(0x10, 0x01),    // key on: bass drum
            ])
            // fmgen loads its rhythm samples only when all six files are
            // there (16-bit mono PCM). The bass drum: a square wave of
            // period samples at 22050 Hz, for 5 s (it starts about 4.3 s
            // after a launch or reset).
            let rate = 22050
            func writeSamples(period: Int) throws {
                let drum = (0..<(rate * 5)).map { Int16($0 % period < period / 2 ? 12000 : -12000) }
                try Self.wavFile(drum, rate: rate).write(to: base.appending(path: "2608_bd.wav"))
                for name in ["sd", "top", "hh", "tom", "rim"] {
                    try Self.wavFile([Int16](repeating: 0, count: 64), rate: rate)
                        .write(to: base.appending(path: "2608_\(name).wav"))
                }
            }
            func play(_ core: EmulatorCore) throws -> (hz: Double?, rms: Double) {
                try core.insertFloppy(drive: 0, url: floppy)
                Self.drain()
                let capture = Self.capture(core, frames: Self.framesToRun)
                let window = capture.samples[(capture.pulled[Self.toneFrom] * 2)...]
                let rms = (window.reduce(0.0) { $0 + Double($1) * Double($1) } / Double(max(window.count, 1))).squareRoot()
                return (capture.frequency(from: Self.toneFrom, to: capture.pulled.count - 1), rms)
            }
            func describe(_ hz: Double?) -> String { hz.map { String(format: "%.2f Hz", $0) } ?? "silence" }
            let low = Double(rate) / 50
            let high = Double(rate) / 25
            try writeSamples(period: 50)
            var afterReset: (hz: Double?, rms: Double) = (nil, 0)
            do {
                let core = try BootTests.makeCore(base: base)
                if EmulatorCore.hasFeature(.fmgen, kind: .pc9821) {
                    #expect(core.setting("USEFMGEN") == (fmgen ? "true" : "false"))
                }
                let launched = try play(core)
                #expect(launched.hz.map { abs($0 / low - 1) < 0.01 } == true,
                        "fmgen \(fmgen): bass drum at launch at \(describe(launched.hz)), expected \(low) Hz")
                try writeSamples(period: 25)
                core.reset()
                afterReset = try play(core)
                #expect(afterReset.hz.map { abs($0 / high - 1) < 0.01 } == true,
                        "fmgen \(fmgen): replaced bass drum after a reset at \(describe(afterReset.hz)), expected \(high) Hz")
            }
            // A launch with the same files plays the same.
            let core = try BootTests.makeCore(base: base)
            let relaunched = try play(core)
            #expect(relaunched.hz.map { abs($0 / high - 1) < 0.01 } == true,
                    "fmgen \(fmgen): bass drum at a launch at \(describe(relaunched.hz)), expected \(high) Hz")
            #expect(abs(relaunched.rms / max(afterReset.rms, 1) - 1) < 0.05,
                    "fmgen \(fmgen): level after a reset \(afterReset.rms), at a launch \(relaunched.rms)")
        }
    }
}
