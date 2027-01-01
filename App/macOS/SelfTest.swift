//
// SelfTest.swift: NP2A --selftest <output-dir> [options]
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import Darwin
import Foundation
import Metal
import MetalKit
import NP2Kit
import QuartzCore
import SwiftUI

/// Runs the real session, renderer and audio output for a number of frames
/// without interaction, then writes screen.png (rendered by
/// the Metal renderer at the default window size and read back) and
/// report.json into the output directory, and exits: 0 on success, 1 on a
/// failed check, 2 on bad arguments, 3 on a timeout. While the machine runs,
/// the renderer presents into a detached CAMetalLayer by default. Only
/// --presentation-window shows a nonactivating MTKView panel. Audio runs
/// muted at the mixer; its level is measured in the render callback before
/// the mute. Afterwards the main window's screen and status bar are laid out
/// in a window that is never shown, to check the window sizing (the
/// "statusBar" section). Without --base-dir the base directory is a fresh temporary one,
/// so user settings are untouched; with it, settings are read but not saved.
/// Preferences and bookmarks stay in memory (AppModel(preview:)), the main
/// window is not opened, and the windows the checks lay out are not
/// restorable and have no autosave names, so a run leaves the app's saved
/// preferences, window frames and saved application state alone.
///
/// The app is sandboxed: every path must be inside the app's container
/// (~/Library/Containers/io.github.shunnag.NP2A/Data/...) or, in Debug
/// builds only, under /private/tmp (a temporary exception entitlement).
@MainActor
enum SelfTest {
    nonisolated static var isRequested: Bool {
        CommandLine.arguments.contains("--selftest")
    }

    static let usage = """
        usage: NP2A --selftest <output-dir> [options]
          Use - as output-dir to create a fresh directory inside the sandbox
          and print its path.
          --report-only     with output-dir -, print the JSON report on stdout
                            and remove this run's generated output on exit
          --frames N        frames to run in real time (default 400)
          --playback-only   finish after the playback report and screenshot,
                            skipping the subsequent UI and device checks
          --playback-timeout N
                            allow N seconds of playback instead of the
                            frame-based limit (requires --playback-only)
          --presentation-window
                            show guest playback in a nonactivating Metal panel
                            (requires --playback-only, hidden by default)
          --presentation-start N
                            show the panel after N frames, before the first
                            timed flip (requires --presentation-window)
          --fast-until N    simulate the first input after N fast frames
                            (playback only, before any scripted keys)
          --floppy PATH     insert a floppy image (read-only) into drive 1
          --floppy-at FRAME delay --floppy until this frame, before its keys
          --test-floppy     generate and boot a floppy with keyboard echo and
                            a sustained 440 Hz FM tone, without external files
          --core-bench      for Scripts/benchmark-app only. With output-dir -,
                            read a 1024-byte boot sector from stdin, play a
                            temporary floppy and return the report on stdout
          --hdd PATH        attach a hard disk image (repeat: the IDE units set to
                            hard disk from the primary master on, then SCSI 0-3);
                            the machine is reset before it runs
          --blank-hdd       create a blank 5 MB HDI (blank.hdi) in the output
                            directory and attach it before the --hdd images;
                            without --floppy the BIOS reads its boot sector,
                            which the status bar's hard disk lamp must show
          --base-dir DIR    use this existing base directory (np2a.ini, ROMs/)
                            instead of a temporary one; its settings are read,
                            not saved (NP2A may still add ROMs/README.txt
                            and States/)
          --keys SCRIPT     scripted keys, FRAME:KEY[+HOLD],... (as np2a-headless),
                            typed through the app's keyboard controller
          --mouse SCRIPT    playback only, FRAME:DX/DY or FRAME:@X/Y
                            (seamless 0...65535), FRAME:L[+HOLD] or FRAME:R[+HOLD]
          --shot-every N    write frame-NNNNNN.png every N frames
          --shot-at N       also capture this frame during playback (repeatable)
          --scene-shots     save up to eight native multi-scene flips after playback
                            (requires timed RS-GPU flips and --playback-only)
          --sample-rate HZ  start the core at HZ (11025, 22050, 44100, 48000, 88200
                            or 96000; default 44100)
          --switch-rate HZ@FRAME
                            at FRAME, set the sample rate to HZ (\(rateChoices)) as the
                            Settings window does and reset the machine, then check
                            that the audio output, the core and the pacer agree
          --save-state FRAME
                            at FRAME, save a state (state.np2s in the output
                            directory) as Machine > Save State does, then check
                            that the sound goes on after it
          --core TYPE       the machine type to run: pc9821 (default) or pc9801
          --rs-cpus N       start the RS-CPU (IA-32) guest profile with 1, 2, 4 or 8 CPUs
          --rs-apic         keep the APIC board with --rs-cpus 1
          --rs-windows2000  apply the Windows 2000 setup with primary IDE and APIC
          --cpus 1|2        choose one or two CPUs for --rs-windows2000 (default 2)
          --cpu-multiplier N, --memory-mb N
                            use the same clock and RAM as a --windows-2000 launch
          --audio-buffer-ms 50|80|100  set the Mac audio target with --rs-windows2000
          --switch          after the run, the app's machine type switch: start
                            the PC-9821 machine, switch to the PC-9801 one through
                            Settings > Machine > Machine mode (Cancel first: the
                            control shows the mode that runs again), open recent
                            images of the other mode (open here, switch and open,
                            a CD-ROM image), save and load a state, reset it with
                            1.44 MB floppy support on, switch back, then switch
                            out of a start that fails; each machine runs with
                            sound through the app's audio output, the Dock icon
                            and the Hard Disk menu follow (in a folder of its own
                            in the base directory; questions answered by the
                            self-test)
        Paths must be in the app container, or (Debug builds) under /private/tmp.
        """

    struct Options {
        var output: URL
        var frames = 400
        var playbackOnly = false
        var playbackTimeout: UInt32?
        var playbackLimit: Double {
            playbackTimeout.map { Double($0) } ?? SelfTest.timeLimit(frames: frames)
        }
        var presentationWindow = false
        var presentationStart: UInt64?
        var fastUntil: UInt64?
        var floppy: URL?
        var floppyFrame: UInt64?
        var testFloppy = false
        var coreBench = false
        var reportOnly = false
        var hardDisks: [URL] = []
        var blankHardDisk = false
        var baseDirectory: URL?
        var keys = KeyScript(events: [])
        var mouse: MouseScript?
        var shotEvery = 0
        var shotFrames = Set<UInt64>()
        var sceneShots = false
        var sampleRate: UInt32 = 44100
        var rateSwitch: (rate: UInt32, frame: UInt64)?
        var saveStateFrame: UInt64?
        var core = CoreKind.pc9821
        var rsProcessors: Int?
        var rsAPIC = false
        var rsWindows2000 = false
        var resources = RSWindows2000Launch.Resources()
        var audioBuffer: RSWindows2000Launch.AudioBuffer?
        var machineTypeSwitch = false
    }

    /// The rates the core starts at (np2a_config.sample_rate).
    nonisolated static let coreRates: [UInt32] = [11025, 22050, 44100, 48000, 88200, 96000]
    /// The rates --switch-rate takes: those the Settings window offers.
    nonisolated static var rateChoices: String {
        MachineSettings.sampleRateChoices.map(String.init).joined(separator: ", ")
    }

    enum ParseError: Error {
        case message(String)
    }

    nonisolated static func parse(_ arguments: [String]) throws -> Options {
        guard let index = arguments.firstIndex(of: "--selftest"), index + 1 < arguments.count,
              !arguments[index + 1].hasPrefix("--") else {
            throw ParseError.message("missing output directory")
        }
        let output = arguments[index + 1]
        var options = Options(output: output == "-"
            ? FileManager.default.temporaryDirectory.appendingPathComponent("NP2A-report-\(UUID().uuidString)", isDirectory: true)
            : URL(fileURLWithPath: output, isDirectory: true))
        var rest = arguments[(index + 2)...]
        func value(_ name: String) throws -> String {
            guard let v = rest.popFirst() else { throw ParseError.message("\(name) needs a value") }
            return v
        }
        while let arg = rest.popFirst() {
            switch arg {
            case "--frames":
                guard let n = Int(try value(arg)), n > 0 else { throw ParseError.message("--frames needs a positive number") }
                options.frames = n
            case "--playback-timeout":
                guard let seconds = UInt32(try value(arg)), seconds > 0 else {
                    throw ParseError.message("--playback-timeout needs a positive number of seconds")
                }
                options.playbackTimeout = seconds
            case "--fast-until":
                guard let n = UInt64(try value(arg)), n > 0 else {
                    throw ParseError.message("--fast-until needs a positive frame number")
                }
                options.fastUntil = n
            case "--floppy":
                options.floppy = URL(fileURLWithPath: try value(arg))
            case "--floppy-at":
                guard let n = UInt64(try value(arg)), n > 0 else {
                    throw ParseError.message("--floppy-at needs a positive frame number")
                }
                options.floppyFrame = n
            case "--test-floppy":
                options.testFloppy = true
            case "--report-only":
                guard output == "-" else {
                    throw ParseError.message("--report-only requires temporary output (-)")
                }
                options.reportOnly = true
            case "--core-bench":
                options.coreBench = true
                options.playbackOnly = true
            case "--hdd":
                options.hardDisks.append(URL(fileURLWithPath: try value(arg)))
            case "--blank-hdd":
                options.blankHardDisk = true
            case "--base-dir":
                options.baseDirectory = URL(fileURLWithPath: try value(arg), isDirectory: true)
            case "--mouse":
                do {
                    options.mouse = try MouseScript(try value(arg))
                } catch {
                    throw ParseError.message("--mouse: \(error)")
                }
            case "--keys":
                do {
                    options.keys = try KeyScript(try value(arg))
                } catch let error as ScriptError {
                    throw ParseError.message("--keys: \(error)")
                }
            case "--scene-shots":
                options.sceneShots = true
            case "--shot-at":
                guard let n = UInt64(try value(arg)), n > 0, options.shotFrames.insert(n).inserted else {
                    throw ParseError.message("--shot-at needs a distinct positive frame number")
                }
            case "--shot-every":
                guard let n = Int(try value(arg)), n > 0 else { throw ParseError.message("--shot-every needs a positive number") }
                options.shotEvery = n
            case "--sample-rate":
                guard let hz = UInt32(try value(arg)), coreRates.contains(hz) else {
                    throw ParseError.message("--sample-rate needs one of \(coreRates.map(String.init).joined(separator: ", "))")
                }
                options.sampleRate = hz
            case "--switch-rate":
                let parts = try value(arg).split(separator: "@", maxSplits: 1).map(String.init)
                guard parts.count == 2, let hz = UInt32(parts[0]), MachineSettings.sampleRateChoices.contains(hz),
                      let frame = UInt64(parts[1]), frame > 0 else {
                    throw ParseError.message("--switch-rate needs HZ@FRAME, HZ one of \(rateChoices), FRAME > 0")
                }
                options.rateSwitch = (hz, frame)
            case "--save-state":
                guard let frame = UInt64(try value(arg)), frame > 0 else {
                    throw ParseError.message("--save-state needs a frame > 0")
                }
                options.saveStateFrame = frame
            case "--rs-apic":
                options.rsAPIC = true
            case "--rs-windows2000":
                options.rsWindows2000 = true
            case "--cpus", "--cpu-multiplier", "--memory-mb":
                let argument = try value(arg)
                do { try options.resources.set(arg, to: argument) }
                catch { throw ParseError.message("invalid or repeated \(arg)") }
            case "--audio-buffer-ms":
                guard options.audioBuffer == nil,
                      let buffer = RSWindows2000Launch.AudioBuffer(argument: try value(arg)) else {
                    throw ParseError.message("--audio-buffer-ms needs one of 50, 80 or 100")
                }
                options.audioBuffer = buffer
            case "--rs-cpus":
                guard let n = Int(try value(arg)), [1, 2, 4, 8].contains(n) else {
                    throw ParseError.message("--rs-cpus needs 1, 2, 4 or 8")
                }
                options.rsProcessors = n
            case "--core":
                guard let kind = CoreKind(rawValue: try value(arg)) else {
                    throw ParseError.message("--core needs pc9821 or pc9801")
                }
                options.core = kind
            case "--presentation-window":
                options.presentationWindow = true
            case "--presentation-start":
                guard let n = UInt64(try value(arg)), n > 0 else {
                    throw ParseError.message("--presentation-start needs a positive frame number")
                }
                options.presentationStart = n
            case "--playback-only":
                options.playbackOnly = true
            case "--switch":
                options.machineTypeSwitch = true
            default:
                // Ignore what the system adds (for example -NSDocumentRevisionsDebugMode).
                if arg.hasPrefix("--") { throw ParseError.message("unknown option \(arg)") }
            }
        }
        if !options.resources.isEmpty && !options.rsWindows2000 {
            throw ParseError.message("--cpus, --cpu-multiplier and --memory-mb require --rs-windows2000")
        }
        if options.audioBuffer != nil && !options.rsWindows2000 {
            throw ParseError.message("--audio-buffer-ms requires --rs-windows2000")
        }
        if options.rsWindows2000 {
            guard options.rsProcessors == nil, !options.rsAPIC, options.core == .pc9821 else {
                throw ParseError.message("--rs-windows2000 requires pc9821 and selects the CPUs and APIC itself")
            }
            options.rsProcessors = options.resources.processors ?? 2
            options.rsAPIC = options.rsProcessors == 1
        }
        if options.rsAPIC && options.rsProcessors != 1 {
            throw ParseError.message("--rs-apic requires --rs-cpus 1")
        }
        if options.rsProcessors != nil && options.core != .pc9821 {
            throw ParseError.message("--rs-cpus requires pc9821")
        }
        if let start = options.presentationStart, !options.presentationWindow || start >= UInt64(options.frames) {
            throw ParseError.message("--presentation-start requires --presentation-window and a frame before the end")
        }
        if options.presentationWindow && (!options.playbackOnly || options.coreBench) {
            throw ParseError.message("--presentation-window requires --playback-only")
        }
        if options.playbackTimeout != nil && (!options.playbackOnly || options.coreBench) {
            throw ParseError.message("--playback-timeout requires --playback-only")
        }
        if options.playbackOnly && options.machineTypeSwitch {
            throw ParseError.message("--playback-only cannot run the --switch checks")
        }
        if options.sceneShots && (!options.playbackOnly || options.coreBench ||
            ProcessInfo.processInfo.environment["NP2A_RS_FLIPS"] != "1" ||
            ProcessInfo.processInfo.environment["NP2A_RS_GPU_TIMING"] != "1") {
            throw ParseError.message("--scene-shots requires playback only and timed RS-GPU flips")
        }
        if !options.shotFrames.isEmpty && (!options.playbackOnly || options.coreBench ||
            options.shotFrames.contains(where: { $0 > UInt64(options.frames) })) {
            throw ParseError.message("--shot-at requires playback only and a frame within --frames")
        }
        if options.mouse != nil && (!options.playbackOnly || options.coreBench) {
            throw ParseError.message("--mouse requires --playback-only")
        }
        if let frame = options.floppyFrame, options.floppy == nil || frame >= UInt64(options.frames) {
            throw ParseError.message("--floppy-at requires --floppy and a frame before --frames")
        }
        if let frame = options.fastUntil {
            guard options.playbackOnly, !options.coreBench, options.rateSwitch == nil,
                  frame < UInt64(options.frames), options.keys.steps.allSatisfy({ $0.frame >= frame }),
                  options.mouse?.steps.allSatisfy({ $0.frame >= frame }) != false else {
                throw ParseError.message("--fast-until requires playback only, before --frames and no earlier input or rate change")
            }
        }
        if options.coreBench {
            guard output == "-", options.floppy == nil, !options.testFloppy, options.baseDirectory == nil,
                  options.hardDisks.isEmpty, !options.blankHardDisk, options.shotEvery == 0,
                  options.saveStateFrame == nil else {
                throw ParseError.message("--core-bench requires temporary output (-) and its own media")
            }
            options.floppy = options.output.appending(path: "benchmark.hdm")
        }
        if options.testFloppy {
            guard options.floppy == nil else { throw ParseError.message("choose --test-floppy or --floppy") }
            options.floppy = options.output.appending(path: "test-\(UUID().uuidString).hdm")
        }
        if let change = options.rateSwitch, change.frame >= UInt64(options.frames) {
            throw ParseError.message("--switch-rate: FRAME must be below --frames (\(options.frames))")
        }
        if let frame = options.saveStateFrame, frame >= UInt64(options.frames) {
            throw ParseError.message("--save-state: FRAME must be below --frames (\(options.frames))")
        }
        return options
    }

    /// Runs of at least this many frames (about five seconds) check what the
    /// status bar's sampler saw.
    static let samplerCheckFrames = 300

    /// Real-time seconds the run may take: the frames at the PC-98's
    /// 56.4 Hz with 50 % slack, plus start-up.
    nonisolated static func timeLimit(frames: Int) -> Double {
        10 + Double(frames) / 56.4 * 1.5
    }

    static func run() {
        let options: Options
        do {
            options = try parse(CommandLine.arguments)
        } catch ParseError.message(let message) {
            FileHandle.standardError.write(Data("selftest: \(message)\n\(usage)\n".utf8))
            exit(2)
        } catch {
            exit(2)
        }
        // Watchdog: never hang (the Settings window checks take some 10 s,
        // the machine type switch some 20 s).
        let switchTime: Double = options.machineTypeSwitch ? 60 : 0
        DispatchQueue.global().asyncAfter(deadline: .now() + options.playbackLimit + 40 + switchTime) {
            FileHandle.standardError.write(Data("selftest: timeout\n".utf8))
            exit(3)
        }
        Task {
            let code = await perform(options)
            exit(code)
        }
    }

    /// Full seconds are used for playback rates and state-save checks.
    /// Sample the remaining audio separately when playback ends.
    @MainActor
    final class Sampler {
        var intervals: [[String: Any]] = []
        private weak var previousOutput: AudioOutput?
        private var previousStats: AudioOutput.Statistics?

        init(audio: AudioOutput?) {
            previousOutput = audio
            previousStats = audio?.statistics
            _ = audio?.takeIntervalPeak()
        }

        func addAudio(_ output: AudioOutput, stats: AudioOutput.Statistics, to sample: inout [String: Any]) {
            // A reset can replace the output and restart its counters.
            let last = output === previousOutput ? previousStats : nil
            sample["audioPeak"] = Double(output.takeIntervalPeak()) / 32768
            sample["audioRMS"] = AudioOutput.Statistics.rms(
                sumSquares: stats.sumSquares &- (last?.sumSquares ?? 0),
                samples: stats.sampleCount &- (last?.sampleCount ?? 0))
            sample["audioDroppedFrames"] = stats.droppedFrames &- (last?.droppedFrames ?? 0)
            sample["audioUnderruns"] = stats.underruns &- (last?.underruns ?? 0)
            sample["audioUnderrunFrames"] = stats.underrunFrames &- (last?.underrunFrames ?? 0)
            previousOutput = output
            previousStats = stats
        }
    }

    /// Drives the renderer like the main window's MTKView does, with one draw
    /// request per display refresh (up to the view's preferred rate), but
    /// into a CAMetalLayer that is in no window, so nothing appears on
    /// screen. Without a screen, or when the display link sends no refresh
    /// within half a second (a sleeping display), a timer at the preferred
    /// rate stands in for it.
    @MainActor
    final class PresentationDriver: NSObject {
        let renderer: MetalScreenRenderer
        let layer = CAMetalLayer()
        private(set) var source = ""
        private var link: CADisplayLink?
        private var timer: Timer?
        private var watchdog: Timer?
        private var linkRefreshes = 0

        private var panel: NSPanel?
        private var view: MTKView?
        private(set) var windowStart: MetalScreenRenderer.Statistics?
        var drawableSize: CGSize { view?.drawableSize ?? layer.drawableSize }
        var usedWindow: Bool { view != nil }

        /// Exercise the app's SwiftUI host and display link as well as Metal.
        /// Neither keyboard focus nor input is routed to the guest here.
        func show() -> Bool {
            guard let screen = NSScreen.main,
                  NSApp.setActivationPolicy(.accessory) else { return false }
            let area = screen.visibleFrame.insetBy(dx: 12, dy: 12)
            let width = floor(min(1024 / max(1, screen.backingScaleFactor),
                                  area.width, (area.height - 44) * 4 / 3))
            guard width >= 128 else { return false }
            let rect = NSRect(x: area.maxX - width, y: area.minY, width: width, height: floor(width * 0.75))
            let window = NSPanel(contentRect: rect, styleMask: [.titled, .closable, .nonactivatingPanel],
                                 backing: .buffered, defer: false)
            window.isRestorable = false
            window.isReleasedWhenClosed = false
            window.hidesOnDeactivate = false
            window.title = "RS-GPU"
            let input = InputController(keyboard: KeyboardController(mapping: KeyMapping(layout: .jis)) { _, _ in })
            input.clickToCapture = false
            let host = NSHostingView(rootView: ScreenArea(renderer: renderer, input: input, startupError: nil)
                .allowsHitTesting(false))
            windowStart = renderer.statistics
            window.contentView = host
            host.layoutSubtreeIfNeeded()
            guard let surface = SelfTest.metalView(in: host), surface.delegate === renderer else {
                window.close()
                return false
            }
            window.orderFrontRegardless()
            view = surface
            panel = window
            source = "EmulatorScreenView display link (\(screen.maximumFramesPerSecond) Hz display)"
            return true
        }

        init(renderer: MetalScreenRenderer, drawableSize: CGSize) {
            self.renderer = renderer
            super.init()
            renderer.configure(layer, drawableSize: drawableSize)
        }

        func start() {
            let rate = Float(MetalScreenRenderer.preferredFramesPerSecond)
            guard let screen = NSScreen.main else {
                startTimer(reason: "no screen")
                return
            }
            let link = screen.displayLink(target: self, selector: #selector(refresh(_:)))
            link.preferredFrameRateRange = CAFrameRateRange(minimum: 30, maximum: rate, preferred: rate)
            link.add(to: .main, forMode: .common)
            self.link = link
            source = "display link of the main screen (\(screen.maximumFramesPerSecond) Hz display)"
            watchdog = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: false) { [weak self] _ in
                MainActor.assumeIsolated {
                    guard let self, self.link != nil, self.linkRefreshes == 0 else { return }
                    self.link?.invalidate()
                    self.link = nil
                    self.startTimer(reason: "the display link sent no refresh within 0.5 s")
                }
            }
        }

        private func startTimer(reason: String) {
            let rate = MetalScreenRenderer.preferredFramesPerSecond
            timer = Timer.scheduledTimer(withTimeInterval: 1 / Double(rate), repeats: true) { [weak self] _ in
                MainActor.assumeIsolated { self?.draw() }
            }
            source = "timer at \(rate) Hz (\(reason))"
        }

        func stop() {
            panel?.orderOut(nil)
            panel?.contentView = nil
            watchdog?.invalidate()
            watchdog = nil
            link?.invalidate()
            link = nil
            timer?.invalidate()
            timer = nil
        }

        @objc private func refresh(_ link: CADisplayLink) {
            linkRefreshes += 1
            draw()
        }

        private func draw() {
            guard view == nil else { return }
            renderer.draw(to: layer)
        }
    }

    private static func seconds(_ duration: Duration) -> Double {
        Double(duration.components.seconds) + Double(duration.components.attoseconds) / 1e18
    }

    private static func decibels(_ value: Double) -> Double? {
        let db = AudioLevelMeter.Level.decibels(value)
        return db.isFinite ? (db * 10).rounded() / 10 : nil
    }

    private static func perform(_ options: Options) async -> Int32 {
        var report: [String: Any] = [:]
        var failures: [String] = []
        // DispatchTime's watchdog stops during system sleep. Use the
        // same awake time for the frame deadline, samples and report.
        let playbackClock = SuspendingClock()
        let started = playbackClock.now
        let fileManager = FileManager.default

        let base: URL
        var temporaryBase: URL?
        if let dir = options.baseDirectory {
            var isDirectory: ObjCBool = false
            guard fileManager.fileExists(atPath: dir.path, isDirectory: &isDirectory), isDirectory.boolValue else {
                FileHandle.standardError.write(Data("selftest: no such directory \(dir.path)\n".utf8))
                return 2
            }
            base = dir
        } else {
            base = fileManager.temporaryDirectory
                .appendingPathComponent("NP2A-selftest-\(UUID().uuidString)", isDirectory: true)
            temporaryBase = base
        }
        var temporaryOutput: URL?
        var benchmarkDisk: Data?
        defer {
            if let temporaryBase { try? fileManager.removeItem(at: temporaryBase) }
            if let temporaryOutput { try? fileManager.removeItem(at: temporaryOutput) }
        }
        let library = EmulatorLibrary(baseDirectory: base)
        do {
            // Only take ownership after exclusive creation of this run's
            // UUID directory. Never clean up a caller-supplied directory.
            let temporary = options.coreBench || options.reportOnly
            try fileManager.createDirectory(at: options.output, withIntermediateDirectories: !temporary)
            if temporary { temporaryOutput = options.output }
            // The report must be written (the App Sandbox lets a Release build
            // write only inside its container and where the user chose).
            let probe = options.output.appending(path: ".selftest-\(UUID().uuidString)")
            do {
                try Data().write(to: probe)
                try? fileManager.removeItem(at: probe)
            } catch {
                FileHandle.standardError.write(Data("selftest: cannot write to \(options.output.path): \(error.localizedDescription)\n".utf8))
                return 2
            }
            if options.coreBench, let image = options.floppy {
                // CoreBench programs fit in the first sector of a blank
                // 2HD. Read one extra byte to reject oversized input.
                var disk = Data()
                while disk.count < 1025, let bytes = try FileHandle.standardInput.read(upToCount: 1025 - disk.count),
                      !bytes.isEmpty {
                    disk.append(bytes)
                }
                guard disk.count == 1024 else {
                    FileHandle.standardError.write(Data("selftest: expected a 1024-byte boot sector\n".utf8))
                    return 2
                }
                disk.count = TestDisks.raw2HDSize
                try disk.write(to: image, options: .withoutOverwriting)
                benchmarkDisk = disk
            } else if !options.reportOnly {
                FileHandle.standardOutput.write(Data("NP2A_SELFTEST_OUTPUT=\(options.output.path)\n".utf8))
            }
            if options.testFloppy, let image = options.floppy {
                let tone = TestDisks.fmSetting(hz: 440)
                try TestDisks.bootFloppy(opnaWrites: TestDisks.fmTone(fnum: tone.fnum, block: tone.block))
                    .write(to: image, options: .withoutOverwriting)
            }
            try library.prepare()
        } catch {
            FileHandle.standardError.write(Data("selftest: \(error.localizedDescription)\n".utf8))
            return 2
        }

        let kind = options.core
        DriveNames.machineType = kind
        // Exercise the same first use as the Mac app. Allow the test
        // runner to choose the host engine through NP2A_RS_ENGINE.
        var configuration = library.configuration(for: kind, rsBackend: options.coreBench ? nil : .automatic)
        if ProcessInfo.processInfo.environment["NP2A_RS_ENGINE"] != nil { configuration.rsBackend = nil }
        configuration.loadSettings = options.baseDirectory != nil
        configuration.saveSettings = false
        configuration.sampleRate = options.sampleRate

        let session = EmulatorSession()
        let renderer: MetalScreenRenderer?
        do {
            renderer = try MetalScreenRenderer(frameStore: session.frameStore)
            renderer?.filter = .sharpBilinear
            renderer?.aspect = .squarePixels
        } catch {
            renderer = nil
            failures.append("renderer: \(error)")
        }
        // The default window's drawable size in pixels: 1.5 times the screen
        // at square pixels, at the main screen's backing scale.
        let backingScale = NSScreen.main?.backingScaleFactor ?? 2
        func windowPixels(_ size: ScreenSize) -> (points: CGSize, pixels: CGSize) {
            let points = ScreenGeometry.zoomedSize(size, aspect: .squarePixels, zoom: 1.5)
            return (points, CGSize(width: points.width * backingScale, height: points.height * backingScale))
        }
        let driver = renderer.map { PresentationDriver(renderer: $0, drawableSize: windowPixels(.pc98).pixels) }

        do {
            var audio = AudioOutput.Options(isMuted: true)
            if let buffer = options.audioBuffer { audio.targetLatency = buffer.seconds }
            try await session.start(configuration: configuration, kind: kind, audio: audio, paused: true)
        } catch {
            failures.append("start: \(error)")
            return finish(report: report, failures: failures, options: options)
        }
        report["machineType"] = kind.rawValue
        report["appVersion"] = NP2AApp.version
        report["includesFMGen"] = EmulatorCore.hasFeature(.fmgen, kind: kind)
        report["playbackOnly"] = options.playbackOnly
        report["playbackLimitSeconds"] = options.playbackLimit
        report["coreVersion"] = EmulatorCore.coreVersion(kind: kind)
        report["neiroKitVersion"] = EmulatorCore.neiroKitVersion(kind: kind)
        report["apiVersion"] = EmulatorCore.apiVersion(kind: kind)
        #if DEBUG
        report["configuration"] = "Debug"
        #else
        report["configuration"] = "Release"
        #endif
        report["baseDirectory"] = base.path
        report["baseDirectoryKind"] = options.baseDirectory == nil ? "temporary" : "given"
        report["settingsDefaults"] = await settingsDefaultsCheck(session, options: options, failures: &failures)

        // Cold-plug the guest CPUs through the same edit and reset as
        // Settings, after checking defaults and before the first frame.
        if let count = options.rsProcessors {
            do {
                let editor = MachineSettingsEditor(kind: kind)
                await editor.load(session)
                guard editor.isLoaded else { throw EmulatorError.invalidState }
                if options.rsWindows2000 {
                    guard let plan = RSWindows2000(editor.settings) else { throw EmulatorError.invalidState }
                    editor.settings = try options.resources.applying(to: plan.configuration(prepareIDE: true))
                    report["rsWindows2000"] = [
                        "multiplier": Int(editor.settings.multiplier), "memoryMB": Int(editor.settings.memoryMB),
                        "pci": editor.settings[bool: "USE98PCI"], "ide": editor.settings.ideEnabled,
                        "voodoo2": editor.settings[number: "rs_v2"],
                        "cirrus": editor.settings[bool: "USE_CLGD"], "npdisp": editor.settings[bool: "rs_nd2"],
                        "soundBoard": Int(editor.settings.soundBoardID), "ioMask": editor.settings[number: "SYSIOMSK"]
                    ] as [String: Any]
                } else {
                    let catalog = editor.catalog
                    guard let index = catalog.cpuPresets.firstIndex(of: "RS-CPU (IA-32)"),
                          let preset = catalog.cpuPresetSettings(index) else { throw EmulatorError.invalidState }
                    for (key, value) in preset { editor.settings[value: key] = value }
                    editor.settings[number: "rs_cpus"] = count
                    editor.settings[bool: "rs_apic"] = options.rsAPIC
                }
                _ = try await editor.commit(to: session, save: false)
                try await session.reset()
                // The command completes before the new status notification reaches the UI.
                let actual = try await session.perform { $0.rsStatus }
                guard actual?.requestedProcessors == count, actual?.processors == count,
                      actual?.hasAPIC == (count > 1 || options.rsAPIC) else {
                    throw EmulatorError.failed
                }
            } catch {
                failures.append("RS CPU selection: \(error)")
            }
        }

        // Disks: hard disks need a reset, so attach them first.
        var hardDisks = options.hardDisks
        if options.blankHardDisk {
            let url = options.output.appending(path: "blank.hdi")
            do {
                try? FileManager.default.removeItem(at: url)
                try EmulatorCore.createHardDisk(at: url, format: .hdi, sizeMB: 5)
                hardDisks.insert(url, at: 0)
            } catch {
                failures.append("create blank.hdi: \(error)")
            }
        }
        if !hardDisks.isEmpty {
            let types = (try? await session.settings(DiskSlot.ideTypeKeys)) ?? [:]
            let slots = DiskSlot.attachOrder(ideTypes: DiskSlot.ideTypeKeys.map { types[$0] }, kind: kind)
            var attached: [[String: Any]] = []
            for (url, slot) in zip(hardDisks, DiskSlot.assign(hardDisks, to: slots)) {
                guard let slot else {
                    failures.append("no compatible hard disk slot for \(url.lastPathComponent)")
                    continue
                }
                do {
                    try await session.setHardDisk(slot, url: url)
                    attached.append(["path": url.path, "slot": "\(slot)"])
                } catch {
                    failures.append("attach \(url.lastPathComponent) as \(slot): \(error)")
                }
            }
            report["hardDisks"] = attached
            do {
                try await session.reset()
            } catch {
                failures.append("reset: \(error)")
            }
        }
        func insertTestFloppy() async {
            guard let floppy = options.floppy else { return }
            do {
                try await session.insertFloppy(drive: 0, url: floppy, readOnly: true)
                report["floppyInsertedAt"] = options.floppyFrame ?? 0
            } catch {
                failures.append("insert floppy: \(error)")
            }
        }
        if options.floppyFrame == nil { await insertTestFloppy() }

        // The keyboard the app uses, sending to the core. Keys with a host
        // key go through the host key mapping (HID usage -> PC-98 code).
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis))
        let frames = UInt64(options.frames)
        let keySteps = options.keys.steps.filter { $0.frame < frames }
        var stops = Set(keySteps.map(\.frame))
        var mouse = MouseScript.Cursor(options.mouse)
        if let script = options.mouse {
            stops.formUnion(script.steps.lazy.map(\.frame).filter { $0 < frames })
        }
        if let frame = options.fastUntil { stops.insert(frame) }
        if let frame = options.presentationStart { stops.insert(frame) }
        if let frame = options.floppyFrame { stops.insert(frame) }
        stops.formUnion(options.shotFrames)
        if options.shotEvery > 0 {
            stops.formUnion(stride(from: UInt64(options.shotEvery), to: frames, by: options.shotEvery))
        }
        if let change = options.rateSwitch {
            stops.insert(change.frame)
        }
        if let frame = options.saveStateFrame {
            stops.insert(frame)
        }
        stops.insert(frames)
        var keyLog: [[String: Any]] = []
        var shots: [String] = []
        var stepIndex = 0
        var rateSwitch: [String: Any]?
        var stateSaved = false

        // Once a second: frames per second, presentation and the audio level.
        let startFrames = (try? await session.perform { $0.frameCount }) ?? 0
        let sampler = Sampler(audio: session.audio)
        let initialCounts = session.frameStore.publicationCounts
        let startSequence = initialCounts.total
        let startFlips = session.frameStore.flips
        if options.sceneShots { session.frameStore.beginSceneSnapshots() }
        let samplerTask = Task { @MainActor in
            var lastFrames = startFrames
            var lastTime = playbackClock.now
            var lastPresentation = renderer?.statistics
            var lastSequence = startSequence
            while !Task.isCancelled {
                try? await playbackClock.sleep(for: .seconds(1))
                if Task.isCancelled { break }
                guard let count = try? await session.perform({ $0.frameCount }), !Task.isCancelled else { break }
                let now = playbackClock.now
                let interval = seconds(now - lastTime)
                var sample: [String: Any] = [
                    "endFrame": count,
                    "frames": count - lastFrames,
                    "seconds": interval,
                    "framesPerSecond": interval > 0 ? Double(count - lastFrames) / interval : 0,
                ]
                let sequence = session.frameStore.sequence
                sample["framesPublished"] = sequence &- lastSequence
                lastSequence = sequence
                if let renderer, let last = lastPresentation {
                    let now = renderer.statistics
                    sample["refreshes"] = now.ticks - last.ticks
                    sample["uploads"] = now.uploads - last.uploads
                    sample["sharedFrames"] = now.sharedFrames - last.sharedFrames
                    sample["draws"] = now.draws - last.draws
                    sample["droppedPresents"] = now.droppedPresents - last.droppedPresents
                    lastPresentation = now
                }
                if let output = session.audio {
                    sampler.addAudio(output, stats: output.statistics, to: &sample)
                }
                sampler.intervals.append(sample)
                lastFrames = count
                lastTime = now
            }
        }

        // Real-time run through the session's pacing, stopping at the frames
        // where input changes or a screenshot is due.
        let runStart = playbackClock.now
        let deadline = runStart + .seconds(options.playbackLimit)
        var pausedTime = Duration.zero
        // The status bar's sampler, as the window runs it.
        let statusSampler = StatusBarSampler()
        let statusTask = Task { @MainActor in
            await statusSampler.run(session: session, keyboard: keyboard)
        }
        if options.presentationWindow && options.presentationStart == nil {
            if driver?.show() != true { failures.append("Cannot open the Metal presentation window") }
        } else {
            driver?.start()
        }
        // Account for all threads (including audio and presentation) only
        // during active playback. Sample at existing stops, never per frame.
        var processCPU: UInt64 = 0
        if options.fastUntil != nil { session.speedMode = .untilInput }
        var cpuStart = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID)
        session.resume()
        for stop in stops.sorted() {
            let timer = Task { @MainActor in
                try await playbackClock.sleep(until: deadline)
                guard !Task.isCancelled else { return }
                // Replaces the pending stop, whose wait then returns false.
                _ = await session.pause(atFrame: 0)
            }
            let reached = await session.pause(atFrame: stop)
            processCPU += clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpuStart
            timer.cancel()
            guard reached else {
                failures.append("timed out before frame \(stop)")
                FileHandle.standardError.write(Data("selftest: timed out before frame \(stop)\n".utf8))
                break
            }
            let pausedAt = playbackClock.now
            if stop == options.presentationStart {
                driver?.stop()
                if driver?.show() != true { failures.append("Cannot open the Metal presentation window") }
            }
            if stop == options.fastUntil {
                if session.speedMode != .untilInput { failures.append("fast forward stopped early") }
                session.resumeOnInput()
                if session.speedMode != .normal { failures.append("fast forward did not end") }
                let stats = session.audio?.statistics
                let skipped = try? await session.perform { $0.fastForwardedAudioFrames }
                report["fastForward"] = [
                    "frames": stop,
                    "skippedAudioFrames": skipped ?? 0,
                    "seconds": seconds(pausedAt - runStart - pausedTime),
                    "processCPUSeconds": Double(processCPU) / 1e9,
                    "underrunFrames": stats?.underrunFrames ?? 0,
                    "underruns": stats?.underruns ?? 0, "droppedFrames": stats?.droppedFrames ?? 0
                ] as [String: Any]
            }
            if stop == options.floppyFrame { await insertTestFloppy() }
            mouse.send(through: stop < frames ? stop : frames - 1)
            while stepIndex < keySteps.count, keySteps[stepIndex].frame == stop {
                let step = keySteps[stepIndex]
                var path = "direct"
                if !PC98Key.lockKeys.contains(step.code), let usage = keyboard.mapping.hidUsage(forPC98Code: step.code) {
                    path = String(format: "hid 0x%02x", usage)
                    if step.isDown { keyboard.keyDown(hidUsage: usage) } else { keyboard.keyUp(hidUsage: usage) }
                } else if step.isDown {
                    keyboard.pressCode(step.code)
                } else {
                    keyboard.releaseCode(step.code)
                }
                keyLog.append(["frame": step.frame, "code": String(format: "0x%02x", step.code),
                               "down": step.isDown, "path": path])
                stepIndex += 1
            }
            if let change = options.rateSwitch, stop == change.frame {
                rateSwitch = await switchSampleRate(session, to: change.rate, atFrame: stop, failures: &failures)
            }
            if let frame = options.saveStateFrame, stop == frame {
                do {
                    try await session.saveState(to: options.output.appending(path: "state.np2s"))
                    stateSaved = true
                } catch {
                    failures.append("state save at frame \(frame): \(error.localizedDescription)")
                }
            }
            if options.shotFrames.contains(stop) ||
                (options.shotEvery > 0 && stop % UInt64(options.shotEvery) == 0) {
                let url = options.output.appending(path: String(format: "frame-%06llu.png", stop))
                do {
                    let png = try await session.perform { core in try core.withFramebuffer { $0.pngData() } }
                    guard let png else { throw CocoaError(.fileWriteUnknown) }
                    try png.write(to: url)
                    shots.append(url.path)
                } catch {
                    failures.append("screenshot at frame \(stop): \(error.localizedDescription)")
                }
            }
            pausedTime += playbackClock.now - pausedAt
            if stop < frames {
                cpuStart = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID)
                session.resume()
            }
        }
        samplerTask.cancel()
        statusTask.cancel()
        let runTime = playbackClock.now - runStart - pausedTime
        // A short playback may have just queued its first picture. Let the
        // display report it before hiding the panel, outside the timed run.
        if let driver, driver.usedWindow {
            let end = playbackClock.now + .milliseconds(500)
            while driver.renderer.statistics.firstWindowPresentationTime == nil,
                  playbackClock.now < end, !Task.isCancelled {
                try? await playbackClock.sleep(for: .milliseconds(10))
            }
        }
        driver?.stop()
        let finalCounts = session.frameStore.publicationCounts
        let framesPublished = finalCounts.total &- startSequence
        if let first = initialCounts.black, let last = finalCounts.black {
            report["publications"] = ["total": framesPublished, "black": last &- first]
        }
        let presentation = renderer?.statistics
        let elapsed = seconds(runTime)
        let framesRun = (try? await session.perform { $0.frameCount }) ?? session.frameCount
        keyboard.releaseAll()
        mouse.finish()
        if let script = options.mouse {
            report["mouse"] = ["sent": mouse.sent, "skippedAfterLastFrame": script.steps.count - mouse.sent]
        }
        if options.sceneShots {
            var images: [[String: Any]] = []
            for (index, scene) in session.frameStore.endSceneSnapshots().enumerated() {
                let name = "scene-\(index + 1).png"
                do {
                    guard let png = scene.pngData() else { throw CocoaError(.fileWriteUnknown) }
                    try png.write(to: options.output.appending(path: name), options: .withoutOverwriting)
                    images.append(["file": name, "render": scene.renderID, "ends": scene.sceneEnds])
                } catch {
                    failures.append("scene screenshot \(name): \(error.localizedDescription)")
                }
            }
            report["sceneShots"] = images
            if images.isEmpty { failures.append("no timed multi-scene flips") }
        }
        report["pageFlipsPublished"] = session.frameStore.flips &- startFlips
        report["framesRequested"] = options.frames
        report["framesRun"] = framesRun
        if let rs = try? await session.perform({ $0.rsStatus }) {
            report["rs"] = [
                "requested": rs.requested.rawValue, "jit": rs.jit, "vm": rs.vm, "tso": rs.tso,
                "decoded": rs.decoded, "scalar": rs.scalar, "assists": rs.assists,
                "boundary": rs.boundary, "compiled": rs.compiled, "runs": rs.runs,
                "iterations": rs.iterations, "memoryRuns": rs.memoryRuns, "rejected": rs.rejected,
                "virtualRuns": rs.virtualRuns, "virtualErrors": rs.virtualErrors,
                "virtualMemoryRuns": rs.virtualMemoryRuns,
                "boost": rs.boost, "boostSaved": rs.boostSaved, "boostLimited": rs.boostLimited,
                "requestedProcessors": rs.requestedProcessors, "processors": rs.processors, "apic": rs.hasAPIC,
                "batches": rs.batches, "parallel": rs.parallel, "jobs": rs.jobs, "conflicts": rs.conflicts,
                "userBatches": rs.userBatches, "userParallel": rs.userParallel, "peak": rs.peak,
                "onlineMask": rs.onlineMask, "starts": rs.starts, "slices": rs.slices, "ipis": rs.ipis
            ] as [String: Any]
        }
        report["elapsedSeconds"] = elapsed
        report["processCPUSeconds"] = Double(processCPU) / 1e9
        report["pausedSeconds"] = seconds(pausedTime)
        report["framesPerSecond"] = elapsed > 0 ? Double(framesRun - startFrames) / elapsed : 0
        report["speedPercent"] = session.speed * 100
        report["sessionFramesPerSecond"] = session.framesPerSecond
        report["emulatedSeconds"] = Double(session.emulatedNanoseconds) / 1e9
        report["pacerResyncs"] = session.resyncCount
        report["intervals"] = sampler.intervals
        if let frame = options.saveStateFrame {
            // The audio level of the sampler's seconds that end before the
            // save and of those that start after it.
            let spans = sampler.intervals.compactMap { sample -> (start: UInt64, end: UInt64, peak: Double)? in
                guard let end = sample["endFrame"] as? UInt64, let frames = sample["frames"] as? UInt64,
                      let peak = sample["audioPeak"] as? Double else { return nil }
                return (end - frames, end, peak)
            }
            // The boot beep can be the only sound of an entire run. Only
            // demand continuity for sound still playing just before saving.
            let before = spans.filter { $0.end <= frame }.map(\.peak)
            let recent = before.last ?? 0
            let after = spans.filter { $0.start >= frame }.map(\.peak)
            let peakAfter = after.max() ?? 0
            report["stateSave"] = ["frame": frame, "saved": stateSaved, "peakBefore": before.max() ?? 0,
                                   "peakImmediatelyBefore": recent, "peakAfter": peakAfter, "intervalsAfter": after.count]
            if stateSaved {
                if after.isEmpty {
                    failures.append("no whole second ran after the state save at frame \(frame)")
                } else if recent > 0, peakAfter == 0 {
                    failures.append("silent after the state save at frame \(frame) (peak \(recent) just before)")
                }
            }
        }
        if !options.keys.isEmpty {
            report["keys"] = ["strokes": options.keys.events.count, "events": keyLog,
                              "layout": "jis", "skippedAfterLastFrame": options.keys.steps.count - keySteps.count]
        }
        if options.shotEvery > 0 || !options.shotFrames.isEmpty {
            report["screenshots"] = shots
        }

        // Audio, measured in the render callback before the mute.
        var audio: [String: Any] = ["requested": true, "muted": true]
        let finalRates = await audioRates(session)
        audio["coreSampleRate"] = finalRates["coreSampleRate"]
        audio["pacerTargetFrames"] = finalRates["pacerTargetFrames"]
        if let rateSwitch {
            audio["rateSwitch"] = rateSwitch
        }
        if let output = session.audio {
            let stats = output.statistics
            var tail: [String: Any] = ["endFrame": framesRun]
            sampler.addAudio(output, stats: stats, to: &tail)
            audio["partialInterval"] = tail
            audio["started"] = true
            audio["sampleRate"] = output.sampleRate
            audio["targetQueuedFrames"] = output.targetQueuedFrames
            if rateSwitch != nil {
                audio["statisticsSince"] = "the rate switch (the reset started a new output)"
            }
            audio["deviceLatencySeconds"] = output.deviceLatency
            audio["renderedFrames"] = stats.renderedFrames
            audio["pulledFrames"] = stats.pulledFrames
            audio["droppedFrames"] = stats.droppedFrames
            audio["underruns"] = stats.underruns
            audio["underrunFrames"] = stats.underrunFrames
            audio["peak"] = stats.peakLevel
            audio["rms"] = stats.rmsLevel
            audio["peakDBFS"] = decibels(stats.peakLevel)
            audio["rmsDBFS"] = decibels(stats.rmsLevel)
            audio["measuredSamples"] = stats.sampleCount
            audio["measuredAt"] = "render callback output, before the mixer volume and mute"
            if stats.pulledFrames == 0 { failures.append("no audio frames were pulled") }
        } else {
            audio["started"] = false
            audio["error"] = session.audioError.map { String(describing: $0) } ?? "unknown"
            failures.append("audio output did not start")
        }
        report["audio"] = audio

        // Screen: render at the default window size, read back from Metal.
        var screen: [String: Any] = [
            "width": session.screenSize.width,
            "height": session.screenSize.height,
            "frameHash": String(format: "%016llx", session.frameStore.contentHash()),
        ]
        if let renderer {
            let (points, pixels) = windowPixels(session.screenSize)
            if let image = renderer.renderImage(pixelSize: pixels), let png = FrameImage.pngData(image) {
                let url = options.output.appending(path: "screen.png")
                do {
                    try png.write(to: url)
                    screen["png"] = url.path
                    screen["renderWidth"] = image.width
                    screen["renderHeight"] = image.height
                    screen["renderPoints"] = [points.width, points.height]
                    screen["backingScale"] = backingScale
                } catch {
                    failures.append("write screen.png: \(error.localizedDescription)")
                }
            } else {
                failures.append("Metal render failed")
            }
            let info = renderer.info
            var rendererReport: [String: Any] = [
                "device": info.deviceName, "pixelFormat": info.pixelFormat,
                "filter": info.filter, "aspect": info.aspect,
            ]
            if let driver, let presentation {
                rendererReport["presentationWindow"] = driver.usedWindow
                if let start = driver.windowStart {
                    rendererReport["windowRefreshes"] = presentation.ticks - start.ticks
                    rendererReport["windowDraws"] = presentation.draws - start.draws
                    rendererReport["windowRetries"] = presentation.windowRetries - start.windowRetries
                    rendererReport["windowPresented"] = presentation.firstWindowPresentationTime != nil
                    if presentation.ticks == start.ticks || presentation.draws == start.draws
                        || presentation.firstWindowPresentationTime == nil {
                        failures.append("No picture was presented in the emulator window")
                    }
                }
                if let start = options.presentationStart { rendererReport["presentationStart"] = start }
                rendererReport["presentation"] = driver.usedWindow
                    ? "MTKView in a nonactivating panel"
                    : "CAMetalLayer in no window, one draw request per display refresh"
                rendererReport["refreshSource"] = driver.source
                rendererReport["drawableSize"] = [driver.drawableSize.width, driver.drawableSize.height]
                rendererReport["refreshes"] = presentation.ticks
                rendererReport["idleRefreshes"] = presentation.idleTicks
                rendererReport["framesPublished"] = framesPublished
                rendererReport["uploads"] = presentation.uploads
                rendererReport["sharedFrames"] = presentation.sharedFrames
                rendererReport["framesNotShown"] = presentation.framesNotShown
                rendererReport["draws"] = presentation.draws
                rendererReport["droppedPresents"] = presentation.droppedPresents
                rendererReport["droppedBusy"] = presentation.droppedBusy
                rendererReport["droppedNoDrawable"] = presentation.droppedNoDrawable
                if framesPublished > 0 && presentation.uploads == 0 {
                    failures.append("the renderer uploaded none of \(framesPublished) published frames")
                }
                if presentation.uploads > 0 && presentation.draws == 0 {
                    failures.append("the renderer presented nothing")
                }
            }
            report["renderer"] = rendererReport
        }
        // Text VRAM: the test floppy writes its message on row 12 and echoes
        // typed keys on row 14.
        if let vram = try? await session.readMemory(address: 0xa0000, count: 25 * 160) {
            var rows: [String: String] = [:]
            for row in 0..<25 {
                let text = TestDisks.text(fromTextVRAM: Array(vram[(row * 160)..<(row * 160 + 160)]))
                if !text.trimmingCharacters(in: .whitespaces).isEmpty {
                    rows[String(format: "%02d", row)] = text
                }
            }
            screen["textRows"] = rows
            screen["textRow12"] = (rows["12"] ?? "").trimmingCharacters(in: .whitespaces)
            screen["textRow14"] = (rows["14"] ?? "").trimmingCharacters(in: .whitespaces)
        }
        // A PC-98 console can scroll the GDC origin beyond row 25.
        // Capture the character plane for scripted RS boot tests only.
        if options.rsProcessors != nil, options.playbackOnly,
           let cells = try? await session.readMemory(address: 0xa0000, count: 0x2000) {
            screen["rsTextPlane"] = Data(cells).base64EncodedString()
        }
        if options.testFloppy, frames - (options.rateSwitch?.frame ?? 0) >= UInt64(samplerCheckFrames),
           screen["textRow12"] as? String != TestDisks.defaultMessage {
            failures.append("the generated test floppy did not print its boot message")
        }
        report["screen"] = screen

        if let floppy = options.floppy {
            let state = session.floppies[0]
            report["floppy"] = ["path": floppy.path, "ready": state.isReady, "readOnly": state.isReadOnly,
                                "inserted": state.path != nil]
            if let benchmarkDisk {
                let counter = try? await session.readMemory(address: 0x26000, count: 4)
                let progress = counter?.withUnsafeBytes { UInt32(littleEndian: $0.loadUnaligned(as: UInt32.self)) } ?? 0
                report["coreBenchProgress"] = progress
                if progress == 0 { failures.append("CoreBench guest did not make progress") }
                if (try? Data(contentsOf: floppy)) != benchmarkDisk { failures.append("CoreBench disk changed") }
            }
        }
        report["messages"] = session.recentMessages.map { ["level": "\($0.level)", "title": $0.title, "text": $0.text] }

        // Repeated measurements need the full playback path but shouldn't
        // open the settings panes and reset the machine between every pair.
        if options.playbackOnly {
            await session.stop()
            DriveNames.machineType = .pc9821
            report["totalSeconds"] = seconds(playbackClock.now - started)
            return finish(report: report, failures: failures, options: options)
        }

        // Key mapping self-check.
        let keyFailures = await keyMappingCheck()
        report["keyMapping"] = ["checks": keyChecks.count + 1, "failures": keyFailures]
        failures += keyFailures

        // Window sizing with the status bar, after the timed run, and what
        // the bar's sampler saw during it.
        var statusBar = await statusBarCheck(session: session, failures: &failures)
        statusBar["message"] = await statusMessageCheck(failures: &failures)
        statusBar["sampler"] = [
            "samples": statusSampler.sampleCount,
            "speedPercent": statusSampler.speedPercent,
            "framesPerSecond": statusSampler.framesPerSecond,
            "floppyLampsSeen": Int(statusSampler.floppyLampsSeen),
            "hardDiskLampSeen": statusSampler.hardDiskLampSeen,
            "cdLampSeen": statusSampler.cdLampSeen,
        ]
        // A run of a few seconds is long enough for the sampler to see the
        // speed and, booting from a floppy, the drive 1 lamp, or, with only
        // a hard disk, the hard disk lamp as the BIOS reads its boot sector;
        // shorter runs only report what it saw.
        if options.frames >= samplerCheckFrames {
            if statusSampler.sampleCount == 0 || statusSampler.speedPercent == 0 {
                failures.append("status bar sampler: \(statusSampler.sampleCount) samples, speed \(statusSampler.speedPercent) %")
            }
            let bootsFromFloppy = options.floppy != nil && options.floppyFrame == nil
            if bootsFromFloppy, statusSampler.floppyLampsSeen & 1 == 0 {
                failures.append("status bar sampler: never saw the drive 1 lamp lit while booting from the floppy")
            }
            if !bootsFromFloppy, !hardDisks.isEmpty, !statusSampler.hardDiskLampSeen {
                failures.append("status bar sampler: never saw the hard disk lamp lit while booting from the hard disk")
            }
        }
        report["statusBar"] = statusBar
        // MIDI with a generated SoundFont (before Restore Defaults, which
        // also checks that sf2_file is empty again).
        report["midi"] = await midiCheck(session, output: options.output, failures: &failures)

        // Photograph the active configuration before Restore Defaults changes it.
        report["settingsPanes"] = await settingsPanesCheck(session, output: options.output, failures: &failures)

        // Restore Defaults, after the timed run (it changes settings).
        report["settingsRestore"] = await settingsRestoreCheck(session, base: base, save: options.baseDirectory == nil,
                                                               failures: &failures)
        report["settingsAdvanced"] = settingsAdvancedCheck(kind: session.kind, failures: &failures)
        report["newDiskSheet"] = await newDiskSheetCheck(session.kind, output: options.output, failures: &failures)
        report["boardSheets"] = await boardSheetsCheck(session, failures: &failures)
        report["menus"] = await menuCheck(output: options.output, failures: &failures)
        report["appIcon"] = await appIconCheck(output: options.output, failures: &failures)
        // Last: it resets the machine.
        report["hardDiskMessage"] = await hardDiskMessageCheck(session, base: base, failures: &failures)

        await session.stop()
        DriveNames.machineType = .pc9821
        // The app's switch, once this run's machine has stopped (one core
        // runs at a time).
        if options.machineTypeSwitch {
            report["machineTypeSwitch"] = await machineTypeSwitchCheck(base: base, output: options.output,
                                                                       failures: &failures)
        }
        report["recentImages"] = recentImagesCheck(output: options.output, failures: &failures)
        report["machineControls"] = await machineControlsCheck(failures: &failures)
        report["totalSeconds"] = seconds(playbackClock.now - started)
        return finish(report: report, failures: failures, options: options)
    }

    /// The app's machine type switch (AppModel.switchMachineType(to:)), on a
    /// model of its own with a library in a new folder of the base
    /// directory and preferences in memory: the PC-9821 machine starts as
    /// at launch, then the switch to the PC-9801 machine, a reset of it with
    /// 1.44 MB floppy support on (the Dock icon turns from RA2 to DA/U2 only
    /// then), the switch back, and a switch whose start fails (injected:
    /// AppModel.failsToStart), out of which the alert's Switch Back button
    /// leads. Each machine must run with sound through the app's audio
    /// output: the render block of the core then active pulls frames.
    private static func machineTypeSwitchCheck(base: URL, output: URL, failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        var phases: [[String: Any]] = []
        func fail(_ message: String) {
            failures.append("machineTypeSwitch: \(message)")
        }
        let folder = base.appending(path: "selftest-switch-\(UUID().uuidString)", directoryHint: .isDirectory)
        defer { try? FileManager.default.removeItem(at: folder) }
        let model = AppModel(preview: true, library: EmulatorLibrary(baseDirectory: folder), machineType: .pc9821)
        model.preferences.isMuted = true
        let dock = DockIcon.shared
        let readStyle = dock.readIconStyle
        dock.readIconStyle = { nil }
        defer {
            dock.readIconStyle = readStyle
            dock.reset()
        }

        /// Runs the machine for about a second and a half and says what it
        /// did: frames, audio pulled by the render callback, the Dock icon.
        func phase(_ name: String, expect kind: CoreKind, icon: AppIcon) async {
            var entry: [String: Any] = ["phase": name]
            let session = model.session
            entry["running"] = session.isRunning
            entry["sessionKind"] = session.kind.rawValue
            entry["machineType"] = model.machineType.rawValue
            entry["preference"] = model.preferences.machineMode.rawValue
            guard session.isRunning, session.kind == kind, model.machineType == kind,
                  model.preferences.machineMode == kind else {
                fail("\(name): the \(kind.rawValue) machine does not run")
                phases.append(entry)
                return
            }
            let startFrames = (try? await session.perform { $0.frameCount }) ?? 0
            let startPulled = session.audio?.statistics.pulledFrames ?? 0
            try? await Task.sleep(for: .milliseconds(1500))
            let frames = ((try? await session.perform { $0.frameCount }) ?? 0) &- startFrames
            let pulled = (session.audio?.statistics.pulledFrames ?? 0) &- startPulled
            entry["frames"] = frames
            entry["audioStarted"] = session.audio != nil
            entry["pulledFrames"] = pulled
            entry["peak"] = session.audio?.statistics.peakLevel ?? 0
            entry["cdDrive"] = session.cdDrive.map { $0 as Any } ?? "none"
            entry["settingsLoaded"] = model.settingsEditor.isLoaded && model.settingsEditor.kind == kind
            entry["dockIcon"] = dock.icon.rawValue
            entry["firstSlot"] = DriveNames.slot(model.catalog.hardDiskSlots[0])
            // Exercise the real Help report without touching the pasteboard
            // or adding the report's system and library details to this log.
            let diagnostics = await Diagnostics.report(model: model)
            let videoOK = diagnostics.contains("\nLatest published frame: #") &&
                (model.renderer == nil || (diagnostics.contains("\nWindow presentation: ") &&
                                          diagnostics.contains("\nRenderer activity: ")))
            entry["videoDiagnostics"] = videoOK
            if !videoOK { fail("\(name): missing frame or presentation diagnostics") }
            if frames < 30 { fail("\(name): \(frames) frames in 1.5 s") }
            if session.audio == nil {
                fail("\(name): no audio output (\(session.audioError.map { String(describing: $0) } ?? "unknown"))")
            } else if pulled == 0 {
                fail("\(name): the render callback pulled no audio frames")
            }
            if !model.settingsEditor.isLoaded || model.settingsEditor.kind != kind {
                fail("\(name): the settings editor holds no \(kind.rawValue) settings")
            }
            if (session.cdDrive != nil) != CoreCatalog(kind).hasCDDrive && kind == .pc9801 {
                fail("\(name): the PC-9801 machine has a CD-ROM drive")
            }
            if dock.icon != icon { fail("\(name): the Dock shows \(dock.icon.rawValue), not \(icon.rawValue)") }
            let slotName = DriveNames.slot(.ide(0))
            if (kind == .pc9801) != slotName.hasPrefix("SASI") { fail("\(name): the first hard disk slot is \(slotName)") }
            for slot in model.catalog.hardDiskSlots {
                let detail = DiskSlotName.name(slot, machine: kind)
                if !detail.hasPrefix(DriveNames.slot(slot, machine: kind)) || (kind == .pc9801 && detail.contains("IDE")) {
                    fail("\(name): the settings and menu disagree on \(slot) (\(detail))")
                }
            }
            // The Hard Disk menu (Drives and the toolbar): every slot the
            // machine has, empty or not, and the CD-ROM drive in its IDE
            // unit's place.
            let menu = model.hardDiskMenuEntries
            entry["hardDiskMenu"] = menu.map { item -> String in
                switch item {
                case .hardDisk(let slot): DriveNames.slot(slot)
                case .cd(let unit): "CD-ROM (IDE #\(unit))"
                }
            }
            let slots = model.catalog.hardDiskSlots.filter { slot in
                if case .ide = slot { return kind == .pc9801 } else { return true }
            }
            if !slots.allSatisfy({ menu.contains(.hardDisk($0)) }) {
                fail("\(name): the Hard Disk menu lacks some of \(slots.map(DriveNames.slot)): \(menu)")
            }
            if let unit = session.cdDrive, !menu.contains(.cd(unit: unit)) { fail("\(name): the Hard Disk menu has no CD-ROM drive") }
            if kind == .pc9801, menu.contains(where: { if case .cd = $0 { true } else { false } }) {
                fail("\(name): the PC-9801 machine's Hard Disk menu has a CD-ROM drive")
            }
            phases.append(entry)
        }

        // The questions NP2A asks while a machine runs, answered here: each
        // one's text and the window it would be a sheet on are kept.
        let questions = QuestionAnswers()
        model.answerQuestion = { alert, window in questions.answer(alert, window) }
        defer { model.answerQuestion = nil }
        let midi = EmulatorCore.hasFeature(.midi, kind: .pc9821) && EmulatorCore.hasFeature(.midi, kind: .pc9801)
        let soundFont = folder.appending(path: "Generated.sf2")
        let recentA = folder.appending(path: "Recent A.d88")
        let recentB = folder.appending(path: "Recent B.d88")
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            try EmulatorCore.createFloppy(at: recentA, format: .d88_2HD)
            try EmulatorCore.createFloppy(at: recentB, format: .d88_2HD)
            if midi {
                // A stale per-mode mirror must never choose a SoundFont for the app.
                try GeneratedSoundFont.data(name: "Switch Test").write(to: soundFont)
                try "[NP2A]\nsf2_file=\(soundFont.path(percentEncoded: false))\n"
                    .write(to: folder.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            }
        } catch {
            fail("cannot prepare the switch test files: \(error.localizedDescription)")
        }
        func recent(_ url: URL) -> DiskBookmark? {
            model.bookmarks.recents(of: .floppy).first { $0.name == url.lastPathComponent }
        }
        func machines(_ bookmark: DiskBookmark?) -> [String] {
            CoreKind.allCases.filter { bookmark?.machines.contains($0) ?? false }.map(\.rawValue)
        }
        func until(_ seconds: Double, _ done: () -> Bool) async {
            for _ in 0..<Int(seconds * 20) where !done() {
                try? await Task.sleep(for: .milliseconds(50))
            }
        }
        func inserted(_ url: URL, drive: Int) -> Bool {
            model.session.floppies[drive].url?.lastPathComponent == url.lastPathComponent
        }

        await model.start()
        await phase("start", expect: .pc9821, icon: .ra43)
        if model.catalog.hasFeature(.rs), model.settingsEditor.isLoaded {
            // Use the button's action on a live single-CPU machine, then
            // check the host-only case without resetting the guest.
            let editor = model.settingsEditor
            let machine = SettingsPaneFooter(pane: .machine, model: model, editor: editor)
            editor.settings[number: "rs_cpus"] = 1
            editor.settings[bool: "rs_apic"] = false
            editor.settings[bool: "USE_BIOS"] = true
            editor.settings.memoryMB = 32
            let start = model.resetCount
            model.reset()
            await until(5) { model.resetCount > start }
            await model.selectRSBackend(.portable)
            let before = try? await model.session.perform { $0.rsStatus }
            if before?.processors != 1 || before?.requested != .portable || !machine.canRestore(.machine) {
                fail("cannot restore the one-CPU RS fixture")
            }
            await captureRSDefaults(model: model, output: output, failures: &failures)
            machine.restore(.machine)
            await model.commitSettings()
            await until(2) { model.preferences.rsBackend == .automatic }
            if !machine.resetPending || machine.canRestore(.machine) || model.resetCount != start + 1 {
                fail("restoring the PC-9821 should wait for a reset")
            }
            model.reset()
            await until(5) { model.resetCount > start + 1 }
            let active = try? await model.session.perform { $0.rsStatus }
            if active?.processors != 2 || active?.hasAPIC != true || active?.requested != .automatic ||
                editor.settings.memoryMB != 64 || editor.settings.multiplier != 32 || editor.settings[bool: "USE_BIOS"] {
                fail("restoring the PC-9821 did not start the two-CPU profile")
            }
            await model.selectRSBackend(.portable)
            if !machine.canRestore(.machine) || machine.resetPending { fail("host-only restore should be available") }
            machine.restore(.machine)
            await until(2) { model.preferences.rsBackend == .automatic }
            let restored = try? await model.session.perform { $0.rsStatus }
            if restored?.requested != .automatic || model.resetCount != start + 2 || machine.resetPending
                || machine.canRestore(.machine) { fail("host-only restore did not apply immediately") }
            // With the CPU already correct, a change made in the Windows
            // sheet must still offer a reset here, until the next boot.
            editor.settings.rsWindowAccelerator = .off
            editor.settings.soundBoardID = 0
            editor.settings[bool: "IDE_BIOS"] = false
            editor.settings.ideTypes[1] = .none
            model.reset()
            await until(5) { model.resetCount > start + 2 }
            if let plan = RSWindows2000(editor.settings) {
                await model.selectRSBackend(.portable)
                model.applyWindows2000(plan, selection: .init(restoreDefaults: true))
                await model.commitSettings()
                await until(2) { model.preferences.rsBackend == .automatic }
                if !machine.resetPending || editor.settings.rsWindowAccelerator != .cirrus ||
                    editor.settings.soundBoardID != 0x04 || editor.settings[bool: "IDE_BIOS"] ||
                    editor.settings.ideTypes[1] != .cdrom ||
                    model.preferences.rsBackend != .automatic {
                    fail("the Windows 2000 sheet did not stage the board and drive changes")
                }
                model.reset()
                await until(5) { model.resetCount > start + 3 }
                if machine.resetPending || !model.windows2000Changes.isEmpty {
                    fail("Windows 2000 changes still pending after reset")
                }
            } else { fail("missing Windows 2000 setup") }
            report["rsDefaults"] = ["processors": restored?.processors ?? 0, "memoryMB": editor.settings.memoryMB,
                                    "backend": model.preferences.rsBackend.rawValue]
        }
        // The SoundFont, one for both machine types: chosen in PC-9821
        // mode through the model (as the open panel's choice is), a file
        // that is no SoundFont refused with the first one playing on; each
        // switch hands it to the core that starts.
        var midiReport: [String: Any] = [:]
        func midiPhase(_ name: String) async {
            guard midi else { return }
            let status = try? await model.session.midiStatus()
            let file = try? await model.session.setting("sf2_file")
            midiReport[name] = ["state": status.map { "\($0.soundFont)" } ?? "none", "name": status?.name ?? "",
                                "sf2_file": file ?? "nil", "store": model.soundFonts.path]
            if status?.soundFont != .loaded || status?.name != "Switch Test" || file != soundFont.path(percentEncoded: false) {
                fail("\(name): the \(model.machineType.rawValue) machine does not play the SoundFont (\(midiReport[name] ?? ""))")
            }
        }
        if midi {
            do {
                let initial = try await model.session.setting("sf2_file")
                if initial != "" || model.soundFonts.isChosen {
                    fail("startup used the per-mode SoundFont without a shared selection")
                }
                let bad = folder.appending(path: "Not a SoundFont.sf2")
                try Data("not a SoundFont".utf8).write(to: bad)
                let editor = model.settingsEditor
                let devices = DevicesPane(model: model, editor: editor)
                func captureBank(_ name: String) {
                    let view = NSHostingView(rootView: VStack(spacing: 0) {
                        Form { devices.synthesizer }.formStyle(.grouped).frame(height: 290)
                        devices.footer
                    }.frame(width: 680))
                    view.setFrameSize(view.fittingSize)
                    view.layoutSubtreeIfNeeded()
                    if let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                        view.cacheDisplay(in: view.bounds, to: bitmap)
                        try? bitmap.representation(using: .png, properties: [:])?.write(to: output.appending(path: name))
                    }
                }
                let resets = model.resetCount
                await model.setSoundFont(bad)
                if model.midiRecognitionHint != nil || model.resetPending { fail("a refused bank suggested a reset") }
                await model.setSoundFont(soundFont)
                midiReport["chosenNotice"] = model.notice.map { [$0.title, $0.message] } ?? []
                if model.notice?.title != String(localized: "SoundFont Loaded") { fail("choosing the SoundFont posts \(midiReport["chosenNotice"] ?? "")") }
                await midiPhase("pc9821 chosen")
                let hint = model.midiRecognitionHint
                if hint == nil || model.notice?.message.contains(hint ?? "") != true || model.resetPending {
                    fail("first connection should only give recovery advice")
                }
                captureBank("devices-midi-hint.png")

                // A board change takes precedence. Undoing it brings back
                // the tip until the first MIDI data reaches the board.
                let smpu = editor.settings[bool: "USE_SMPU"]
                editor.settings[bool: "USE_SMPU"] = !smpu
                await model.commitSettings()
                if !devices.footer.resetPending || !model.midiBoardResetPending || model.midiRecognitionHint != nil {
                    fail("a MIDI board change did not replace the tip with Reset Now")
                }
                captureBank("devices-midi-reset.png")
                editor.settings[bool: "USE_SMPU"] = smpu
                await model.commitSettings()
                if devices.footer.resetPending || model.midiRecognitionHint != hint {
                    fail("undoing a MIDI board change left the reset notice")
                }
                let bytes = model.session.midiBytes
                try await model.session.perform { core in
                    try core.debugOut8(port: 0xe0d2, value: 0x3f)
                    try core.debugOut8(port: 0xe0d0, value: 0xc0)
                    try core.debugOut8(port: 0xe0d0, value: 0)
                }
                await until(2) { model.midiConnectionStart == nil }
                if model.session.midiBytes <= bytes || model.midiConnectionStart != nil || model.midiRecognitionHint != nil {
                    fail("MIDI activity did not clear the tip")
                }
                let other = folder.appending(path: "Replacement.sf2")
                try GeneratedSoundFont.data(name: "Replacement").write(to: other)
                await model.setSoundFont(other)
                if model.midiDisplay.title != "Replacement" || model.midiRecognitionHint != nil || model.resetPending {
                    fail("a live SoundFont change did not switch cleanly")
                }
                await model.setSoundFont(soundFont)
                if model.resetCount != resets || model.midiRecognitionHint != nil { fail("switching banks suggested or performed a reset") }
                midiReport["recognition"] = ["firstConnection": hint ?? "", "bytesReceived": model.session.midiBytes,
                                             "resets": model.resetCount - resets]
                // The normal self-test stays offline. Opt in to exercise the
                // signed app's network entitlement, notice and live switch.
                if ProcessInfo.processInfo.environment["NP2A_TEST_FLUIDR3"] == "1" {
                    model.downloadStandardSoundFont()
                    editor.settings[bool: "USE_SMPU"] = !smpu
                    await model.soundFontDownload?.value
                    if editor.settings[bool: "USE_SMPU"] == smpu { fail("download overwrote a pending edit") }
                    editor.settings[bool: "USE_SMPU"] = smpu
                    let status = try await model.session.midiStatus()
                    let file = try await model.session.setting("sf2_file")
                    let store = model.soundFonts
                    midiReport["fluidR3"] = ["name": status.name, "file": file, "error": model.soundFontProblem ?? ""]
                    if !store.hasStandard || store.source != .standard || status.soundFont != .loaded || model.midiRecognitionHint != nil
                        || model.midiDisplay.title != status.name
                        || file != store.standard.url.path(percentEncoded: false)
                        || editor.applied[text: "sf2_file"] != file || editor.settings[text: "sf2_file"] != file
                        || store.customPath != soundFont.path(percentEncoded: false) {
                        fail("standard SoundFont: \(midiReport["fluidR3"] ?? "")")
                    }
                    captureBank("devices-standard.png")
                    await model.selectSoundFont(.custom)
                    if model.midiDisplay.title != "Switch Test" { fail("stale SoundFont title after switching back") }
                    await midiPhase("pc9821 restored custom")
                    captureBank("devices-custom.png")
                    await model.deleteStandardSoundFont()
                    if store.hasStandard || FileManager.default.fileExists(atPath: store.standard.url.path) {
                        fail("downloaded SoundFont was not removed")
                    }
                    await midiPhase("pc9821 after deleting the download")
                }
                await model.setSoundFont(bad)
                midiReport["refusedNotice"] = model.notice.map { [$0.title, $0.message] } ?? []
                if model.notice?.title != String(localized: "SoundFont Not Loaded") { fail("a file that is no SoundFont posts \(midiReport["refusedNotice"] ?? "")") }
                await midiPhase("pc9821 after a refused file")
            } catch {
                fail("cannot write the SoundFonts: \(error.localizedDescription)")
            }
        }
        // Settings > General: the reset notice shows only while a font
        // change waits for a reset (the footer is taller with it).
        do {
            let footerWindow = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 200), styleMask: [.titled],
                                        backing: .buffered, defer: true)
            footerWindow.isReleasedWhenClosed = false
            footerWindow.isRestorable = false
            let footer = NSHostingView(rootView: SettingsPaneFooter(pane: .general, model: model, editor: model.settingsEditor))
            footerWindow.contentView = footer
            func height() async -> Double {
                footer.layoutSubtreeIfNeeded()
                try? await Task.sleep(for: .milliseconds(150))
                footer.layoutSubtreeIfNeeded()
                return footer.fittingSize.height
            }
            let font = model.settingsEditor.settings[text: "fontfile"]
            let before = await height()
            model.settingsEditor.settings[text: "fontfile"] = folder.appending(path: "font.bmp").path(percentEncoded: false)
            await model.commitSettings()
            let pending = model.pendingResetChanges.contains("fontfile")
            if SettingsPaneFooter(pane: .input, model: model, editor: model.settingsEditor).resetPending {
                fail("a font change made Input offer a reset")
            }
            let during = await height()
            model.settingsEditor.settings[text: "fontfile"] = font
            await model.commitSettings()
            let after = await height()
            report["generalResetNotice"] = ["heightBefore": before, "heightWithAFontChange": during, "heightAfterUndoing": after,
                                            "fontChangeWaitsForAReset": pending]
            if !pending { fail("a font change does not wait for a reset") }
            if !(during > before + 10) || abs(after - before) > 0.5 {
                fail("the General pane's reset notice does not follow the font change (\(before), \(during), \(after) pt)")
            }
            footerWindow.contentView = nil
            footerWindow.close()
        }

        // Open Recent: A, opened in PC-9821 mode.
        model.open([recentA])
        await until(3) { inserted(recentA, drive: 0) && model.session.floppies[0].isReady && recent(recentA) != nil }
        model.toggleWriteProtect(0)
        await until(3) {
            model.session.floppies[0].isReady && model.session.floppies[0].isReadOnly
                && model.bookmarks.mountedBookmark(.floppy(0))?.isWriteProtected == true
        }
        if !model.session.floppies[0].isReadOnly { fail("FDD1 did not become write protected") }
        var recents: [String: Any] = ["A opened in pc9821": machines(recent(recentA))]
        if machines(recent(recentA)) != ["pc9821"] { fail("A opened in PC-9821 mode is recorded as \(machines(recent(recentA)))") }

        // The switch question: its paragraphs, with Resume off and on.
        let resume = model.preferences.resume
        var switchTexts: [String: Any] = [:]
        for on in [false, true] {
            model.preferences.resume = on
            let alert = model.switchQuestion(to: .pc9801)
            let paragraphs = alert.informativeText.components(separatedBy: "\n\n")
            switchTexts[on ? "resume on" : "resume off"] = ["title": alert.messageText, "message": alert.informativeText]
            if paragraphs.count != (on ? 2 : 1) {
                fail("the switch question has \(paragraphs.count) paragraphs with Resume \(on ? "on" : "off")")
            }
            if alert.informativeText.contains("。 ") || !alert.messageText.contains(CoreKind.pc9801.displayName) {
                fail("the switch question's text: \(alert.messageText) / \(alert.informativeText)")
            }
        }
        model.preferences.resume = resume
        report["switchQuestion"] = switchTexts

        // The two sections of Sound: shared output, machine-specific mixer.
        model.preferences.volume = 0.375
        model.settingsEditor.settings.fmVolume = 37
        await model.commitSettings()

        if model.settingsEditor.catalog.has("usehdrvn") {
            // Resolve a real sandbox bookmark in this model's temporary
            // library. The same INI path alone must not grant access.
            let prior = model.settingsEditor.settings
            let name = AppModel.sharedFolderBookmark
            let share = folder.appending(path: "RS 読み取り", directoryHint: .isDirectory)
            do {
                try FileManager.default.createDirectory(at: share, withIntermediateDirectories: false)
                model.settingsEditor.settings[bool: "use_hdrv"] = true
                model.settingsEditor.settings[number: "hdrv_acc"] = 1
                model.settingsEditor.settings[bool: "usehdrvn"] = true
                model.settingsEditor.settings[text: "hdrvroot"] = share.path(percentEncoded: false)
                if !(await model.commitSettings()) || model.sharedFolderAccess != nil {
                    fail("the NT share accepted a path without a folder bookmark")
                }
                model.bookmarks.setFolder(share, name: name)
                await model.updateSharedFolderAccess()
                if model.sharedFolderAccess != .readOnly {
                    fail("the NT share could not open the selected folder read-only")
                }
                model.bookmarks.setFolder(nil, name: name)
                await model.updateSharedFolderAccess()
                if model.sharedFolderAccess != nil || model.bookmarks.folderAccessMode(name: name) != nil {
                    fail("the NT share retained a revoked bookmark")
                }
                report["ntFolder"] = ["unselected", "read-only", "revoked"]
            } catch {
                fail("could not create the NT folder fixture: \(error.localizedDescription)")
            }
            model.settingsEditor.settings = prior
            if !(await model.commitSettings()) { fail("could not restore the shared-folder settings") }
        }

        // Exercise the real menu binding and the key path together. There
        // is no persistent change to the volume or the background mute.
        let beforeMute = model.session.audio?.isMuted
        model.speedMode = .untilInput
        model.input.focusLost()
        if model.speedMode != .untilInput { fail("focus change ended fast forward") }
        model.input.keyboard.pressCode(PC98Key.shift)
        model.input.keyboard.releaseCode(PC98Key.shift)
        if model.speedMode != .normal || model.session.audio?.isMuted != beforeMute {
            fail("fast forward did not preserve mute or return to normal on a key")
        }

        // The toolbar also works when Settings > Input was never opened.
        let captureOnClick = Bindable(model).clickToCapture
        if !captureOnClick.wrappedValue || !model.input.clickToCapture { fail("click to capture is not on by default") }
        if model.seamlessMouse || model.input.usesSeamlessMouse { fail("seamless mouse must be opt-in") }
        model.seamlessMouse = true
        if !model.input.usesSeamlessMouse || captureOnClick.wrappedValue { fail("seamless mouse did not take over") }
        captureOnClick.wrappedValue = true
        if model.input.usesSeamlessMouse { fail("click capture should suspend seamless mouse") }
        captureOnClick.wrappedValue = false
        if !model.input.usesSeamlessMouse { fail("toolbar lost seamless mouse") }
        if model.preferences.clickToCapture || model.input.clickToCapture {
            fail("turning off click to capture did not reach both the preference and the screen")
        }

        // Settings > Machine > Machine mode: the segmented control asks in a
        // sheet on the Settings window (here a window of the self-test's
        // own, made SettingsWindowLayout's) and shows the mode that runs
        // again after Cancel; answered with the switch, it switches.
        let settingsWindow = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 320), styleMask: [.titled],
                                      backing: .buffered, defer: true)
        settingsWindow.isReleasedWhenClosed = false
        settingsWindow.isRestorable = false
        let sectionView = NSHostingView(rootView: Form { MachineTypeSection(model: model) }.formStyle(.grouped))
        settingsWindow.contentView = sectionView
        let layoutWindow = SettingsWindowLayout.shared.window
        SettingsWindowLayout.shared.window = settingsWindow
        defer {
            SettingsWindowLayout.shared.window = layoutWindow
            settingsWindow.contentView = nil
            settingsWindow.close()
        }
        func control() async -> NSSegmentedControl? {
            sectionView.layoutSubtreeIfNeeded()
            try? await Task.sleep(for: .milliseconds(100))
            sectionView.layoutSubtreeIfNeeded()
            return segmentedControl(in: sectionView)
        }
        var section: [String: Any] = [:]
        if let segments = await control() {
            section["before"] = segments.selectedSegment
            // Cancel.
            questions.answers = [.alertSecondButtonReturn]
            let asked = questions.asked.count
            segments.selectedSegment = 1
            segments.sendAction(segments.action, to: segments.target)
            await until(3) { questions.asked.count > asked }
            try? await Task.sleep(for: .milliseconds(300))
            let afterCancel = await control()?.selectedSegment ?? -1
            section["afterCancel"] = afterCancel
            section["question"] = questions.asked.last ?? [:]
            section["questionWindow"] = questions.windows.last.map { $0 === settingsWindow ? "Settings" : "other" } ?? "none"
            if questions.asked.count != asked + 1 { fail("the segmented control asked \(questions.asked.count - asked) questions") }
            if questions.windows.last.map({ $0 !== settingsWindow }) ?? true {
                fail("the segmented control's question is not on the Settings window")
            }
            if afterCancel != 0 || model.machineType != .pc9821 {
                fail("after Cancel the segmented control shows segment \(afterCancel), the machine is \(model.machineType.rawValue)")
            }
            // The switch.
            questions.answers = [.alertFirstButtonReturn]
            if let segments = await control() {
                segments.selectedSegment = 1
                segments.sendAction(segments.action, to: segments.target)
            }
            await until(15) { model.machineType == .pc9801 && model.session.isRunning && !model.isSwitchingMachineType }
            let afterSwitch = await control()?.selectedSegment ?? -1
            section["afterSwitch"] = afterSwitch
            if afterSwitch != 1 { fail("after the switch the segmented control shows segment \(afterSwitch)") }
        } else {
            section["control"] = "not found: switched with AppModel.chooseMachineType"
            fail("no segmented control in Settings > Machine > Machine mode")
            questions.answers = [.alertFirstButtonReturn]
            if !(await model.chooseMachineType(.pc9801, from: settingsWindow)) {
                fail("the switch to pc9801 failed: \(model.startupError ?? "")")
            }
        }
        report["machineModeControl"] = section
        await phase("pc9801", expect: .pc9801, icon: .ra2)
        if model.preferences.volume != 0.375 || model.settingsEditor.settings.fmVolume != CoreCatalog(.pc9801).defaults.fmVolume {
            fail("PC-9801 did not keep shared output and load its own mixer")
        }
        if captureOnClick.wrappedValue || model.input.clickToCapture { fail("the mode switch lost the click preference") }
        if !model.input.usesSeamlessMouse { fail("the mode switch lost seamless mouse") }
        model.seamlessMouse = false
        captureOnClick.wrappedValue = true
        if !model.preferences.clickToCapture || !model.input.clickToCapture || model.input.isMouseCaptured {
            fail("turning on click to capture should wait for the next click")
        }
        model.settingsEditor.settings.fmVolume = 48
        await model.commitSettings()
        await midiPhase("pc9801 after the switch")
        if midi {
            if model.midiRecognitionHint != nil { fail("a new machine inherited the connection tip") }
            await model.setSoundFont(soundFont)
            if model.midiRecognitionHint != nil || model.midiBoardResetPending { fail("reloading the active bank suggested a reset") }
            // A note through the PC-9801 machine's MPU-PC98II (on by
            // default), then Machine > MIDI Panic.
            do {
                try await model.session.perform { core in
                    for (port, value) in [(UInt16(0xe0d2), UInt8(0x3f)), (0xe0d0, 0x90), (0xe0d0, 69), (0xe0d0, 0x64)] {
                        try core.debugOut8(port: port, value: value)
                    }
                }
                try? await Task.sleep(for: .milliseconds(200))
                let voices = try await model.session.midiStatus().activeVoices
                midiReport["pc9801 note"] = ["activeVoices": voices, "canPanic": model.canPanicMIDI]
                if voices < 1 { fail("a note in PC-9801 mode does not sound") }
                if !model.canPanicMIDI { fail("MIDI Panic is not available while the MPU-PC98II plays") }
                model.midiPanic()
                try? await Task.sleep(for: .milliseconds(300))
                let after = try await model.session.midiStatus().activeVoices
                midiReport["pc9801 after panic"] = after
                if after != 0 { fail("MIDI Panic left \(after) voices sounding") }
            } catch {
                fail("MIDI in PC-9801 mode: \(error)")
            }
        }

        // Open Recent in PC-9801 mode: A asks (opened in PC-9821 mode
        // only); opened here, it is recorded for both and then opens
        // without asking.
        let opening = recent(recentA)?.opening(in: .pc9801)
        recents["A in pc9801 before"] = ["opening": "\(opening as Any)",
                                         "subtitle": recent(recentA).flatMap(model.recentSubtitle) ?? "none"]
        if opening != .asks(target: .pc9821, canOpenHere: true) { fail("A in PC-9801 mode: \(opening as Any)") }
        if let bookmark = recent(recentA) {
            questions.answers = [.alertSecondButtonReturn]
            let asked = questions.asked.count
            model.openRecent(bookmark) { model.insertRecent(bookmark, drive: 1) }
            await until(5) { inserted(recentA, drive: 1) && recent(recentA)?.machines.count == 2 }
            recents["A opened in pc9801"] = ["question": questions.asked.last ?? [:],
                                             "questionWindow": (questions.windows.last ?? nil) == nil ? "none (main window: none here)" : "a window",
                                             "machines": machines(recent(recentA)),
                                             "subtitle": recent(recentA).flatMap(model.recentSubtitle) ?? "none"]
            if questions.asked.count != asked + 1 || (questions.asked.last?["buttons"] as? [String])?.count != 3 {
                fail("A in PC-9801 mode: not one question with three buttons")
            }
            if !inserted(recentA, drive: 1) { fail("A was not opened in PC-9801 mode") }
            if machines(recent(recentA)) != ["pc9821", "pc9801"] { fail("A opened in both is recorded as \(machines(recent(recentA)))") }
            if let again = recent(recentA) {
                var opened = 0
                model.openRecent(again) { opened += 1 }
                if opened != 1 || questions.asked.count != asked + 1 { fail("A asks again in PC-9801 mode") }
                if model.recentSubtitle(again) != nil { fail("A still has a secondary text in PC-9801 mode") }
            }
        }
        // A CD-ROM image in PC-9801 mode: the switch only, and why.
        let disc = DiskBookmark(name: "Disc.iso", path: folder.appending(path: "Disc.iso").path,
                                kind: .cdrom, data: Data(), machines: [.pc9821])
        do {
            questions.answers = [.alertSecondButtonReturn]
            let asked = questions.asked.count
            var opened = 0
            model.openRecent(disc) { opened += 1 }
            await until(3) { questions.asked.count > asked }
            try? await Task.sleep(for: .milliseconds(100))
            let question = questions.asked.last ?? [:]
            recents["CD-ROM image in pc9801"] = question
            let buttons = question["buttons"] as? [String] ?? []
            if questions.asked.count != asked + 1 || buttons.count != 2 || opened != 0 {
                fail("a CD-ROM image in PC-9801 mode: \(questions.asked.count - asked) questions, buttons \(buttons), opened \(opened)")
            }
            if !((question["message"] as? String) ?? "").contains("CD-ROM") {
                fail("a CD-ROM image in PC-9801 mode: the question does not say why")
            }
        }
        // B, opened in PC-9801 mode only.
        model.insertFloppy(recentB, drive: 0)
        await until(3) { inserted(recentB, drive: 0) && recent(recentB) != nil }
        recents["B opened in pc9801"] = machines(recent(recentB))
        if machines(recent(recentB)) != ["pc9801"] { fail("B opened in PC-9801 mode is recorded as \(machines(recent(recentB)))") }

        // Save State and Load State each say so in the status bar.
        var states: [String: Any] = [:]
        model.toggleWriteProtect(0)
        await until(3) { model.bookmarks.mountedBookmark(.floppy(0))?.isWriteProtected == true }
        model.saveState(slot: 1)
        await until(5) { model.notice?.title == String(localized: "State Saved") }
        states["afterSave"] = model.notice.map { [$0.title, $0.message] } ?? []
        model.ejectFloppy(0)
        await until(3) { model.session.floppies[0].isEmpty && model.bookmarks.mountedBookmark(.floppy(0)) == nil }
        if !model.session.floppies[0].isEmpty { fail("FDD1 was not ejected before loading the state") }
        model.loadState(slot: 1)
        await until(5) { model.notice?.title == String(localized: "State Loaded") }
        await until(2) { inserted(recentB, drive: 0) && model.session.floppies[0].isReadOnly }
        let restored = model.bookmarks.mountedBookmark(.floppy(0))
        let protectedSlot = restored?.name == recentB.lastPathComponent && restored?.isWriteProtected == true
            && inserted(recentB, drive: 0) && model.session.floppies[0].isReadOnly
        states["restoredProtectedFloppy"] = protectedSlot
        if !protectedSlot { fail("Load State lost the protected floppy or its bookmark") }
        states["afterLoad"] = model.notice.map { [$0.title, $0.message] } ?? []
        let slot = 1
        if model.notice?.title != String(localized: "State Loaded") || model.notice?.message != String(localized: "Loaded from slot \(slot).") {
            fail("Load State posts \(states["afterLoad"] ?? [])")
        }
        report["stateNotices"] = states

        // 1.44 MB floppy support: the icon changes at the reset, not before.
        if model.session.isRunning {
            if midi {
                await model.removeSoundFont()
                await model.setSoundFont(soundFont)
                if model.midiRecognitionHint == nil { fail("reconnecting the PC-9801 MIDI board did not show the tip") }
            }
            model.settingsEditor.settings[bool: MachineIcon.floppy144Key] = true
            await model.commitSettings()
            var entry: [String: Any] = ["phase": "1.44 MB support set", "dockIcon": dock.icon.rawValue,
                                        "resetPending": model.pendingResetChanges]
            if dock.icon != .ra2 { fail("the Dock icon changed before the reset") }
            if !model.pendingResetChanges.contains(MachineIcon.floppy144Key) { fail("USE144FD does not wait for a reset") }
            if model.midiBoardResetPending { fail("a floppy change was attributed to the MIDI board") }
            model.reset()
            for _ in 0..<100 where dock.icon != .dau2 {
                try? await Task.sleep(for: .milliseconds(50))
            }
            entry["dockIconAfterReset"] = dock.icon.rawValue
            if dock.icon != .dau2 { fail("the Dock does not show DA/U2 after the reset with 1.44 MB support") }
            if model.midiRecognitionHint != nil { fail("the MIDI connection tip survived a machine reset") }
            phases.append(entry)
            await phase("pc9801 with 1.44 MB support", expect: .pc9801, icon: .dau2)
        }

        // Switch before SwiftUI delivers the last edit's onChange.
        model.settingsEditor.settings.fmVolume = 49
        if !(await model.switchMachineType(to: .pc9821)) { fail("the switch back to pc9821 failed: \(model.startupError ?? "")") }
        await phase("back to pc9821", expect: .pc9821, icon: .ra43)
        if model.preferences.volume != 0.375 || model.settingsEditor.settings.fmVolume != 37 {
            fail("PC-9821 did not keep shared output and recover its own mixer")
        }
        let protected = inserted(recentA, drive: 0) && model.session.floppies[0].isReady && model.session.floppies[0].isReadOnly
        report["writeProtectedAfterSwitch"] = protected
        if !protected { fail("FDD1 lost its disk or write protection after switching back") }

        // Open Recent in PC-9821 mode: B asks (opened in PC-9801 mode
        // only); Switch and Open switches and opens it there, and B stays
        // recorded for PC-9801 mode alone. A opens without asking.
        if let bookmark = recent(recentA) {
            var opened = 0
            let asked = questions.asked.count
            model.openRecent(bookmark) { opened += 1 }
            if opened != 1 || questions.asked.count != asked { fail("A, opened in both modes, asks in PC-9821 mode") }
        }
        if let bookmark = recent(recentB) {
            let opening = bookmark.opening(in: .pc9821)
            if opening != .asks(target: .pc9801, canOpenHere: true) { fail("B in PC-9821 mode: \(opening)") }
            questions.answers = [.alertFirstButtonReturn]
            let asked = questions.asked.count
            model.openRecent(bookmark) { model.insertRecent(bookmark, drive: 1) }
            await until(15) {
                model.machineType == .pc9801 && model.session.isRunning && !model.isSwitchingMachineType
                    && inserted(recentB, drive: 1)
            }
            recents["B switched and opened"] = ["question": questions.asked.last ?? [:],
                                                "machineType": model.machineType.rawValue,
                                                "inserted": inserted(recentB, drive: 1),
                                                "machines": machines(recent(recentB))]
            if questions.asked.count != asked + 1 { fail("B in PC-9821 mode: \(questions.asked.count - asked) questions") }
            if model.machineType != .pc9801 || !inserted(recentB, drive: 1) {
                fail("Switch and Open did not open B in PC-9801 mode")
            }
            if model.preferences.volume != 0.375 || model.settingsEditor.settings.fmVolume != 49 {
                fail("Switch and Open did not return to the PC-9801 mixer and shared output")
            }
            if machines(recent(recentB)) != ["pc9801"] { fail("B after Switch and Open is recorded as \(machines(recent(recentB)))") }
            if !(await model.switchMachineType(to: .pc9821)) { fail("the switch back to pc9821 failed: \(model.startupError ?? "")") }
            await phase("back to pc9821 after Open Recent", expect: .pc9821, icon: .ra43)
        }
        report["openRecent"] = recents

        // A start that fails: no machine runs, the alert says so and offers
        // to switch back, which works.
        model.failsToStart = .pc9801
        let failed = await model.switchMachineType(to: .pc9801)
        var failure: [String: Any] = [
            "switched": failed, "running": model.session.isRunning, "machineType": model.machineType.rawValue,
            "startupError": model.startupError ?? "none", "dockIcon": dock.icon.rawValue,
            "controlsEnabled": model.machineTypeControlsEnabled,
        ]
        let alert = model.alert
        failure["alertTitle"] = alert?.title ?? "none"
        failure["alertActions"] = alert?.actions.map(\.title) ?? []
        if failed || model.session.isRunning { fail("the injected start failure started a machine") }
        if model.startupError == nil { fail("no start-up error after the failed start") }
        if !model.machineTypeControlsEnabled { fail("the machine type controls are disabled after the failed start") }
        if dock.icon != .ra2 { fail("the Dock shows \(dock.icon.rawValue) after the failed PC-9801 start") }
        // Settings > Machine > Machine mode shows the mode NP2A has (the
        // one whose start failed).
        let expectedSegment = model.machineType == .pc9821 ? 0 : 1
        let segmentAfterFailure = await control()?.selectedSegment ?? -1
        failure["segmentedControl"] = segmentAfterFailure
        if segmentAfterFailure != expectedSegment {
            fail("after the failed start the segmented control shows segment \(segmentAfterFailure), not \(expectedSegment)")
        }
        model.failsToStart = nil
        if let action = alert?.actions.first, action.title.contains("PC-9821") {
            model.alert = nil
            action.perform()
            for _ in 0..<200 where !(model.session.isRunning && model.machineType == .pc9821 && !model.isSwitchingMachineType) {
                try? await Task.sleep(for: .milliseconds(50))
            }
        } else {
            fail("the start failure alert offers no switch back to PC-9821 (\(alert?.actions.map(\.title) ?? []))")
        }
        let segmentAfterSwitchBack = await control()?.selectedSegment ?? -1
        failure["segmentedControlAfterSwitchBack"] = segmentAfterSwitchBack
        if segmentAfterSwitchBack != 0 { fail("after the switch back the segmented control shows segment \(segmentAfterSwitchBack)") }
        phases.append(["phase": "failed start", "result": failure])
        await phase("switched back after the failure", expect: .pc9821, icon: .ra43)
        model.alert = nil
        if midi {
            await midiPhase("pc9821 at the end")
            await model.removeSoundFont()
            let status = try? await model.session.midiStatus()
            midiReport["removed"] = ["state": status.map { "\($0.soundFont)" } ?? "none", "store": model.soundFonts.path]
            if status?.soundFont != MIDIStatus.SoundFontState.none || model.soundFonts.path != "" {
                fail("Remove left \(midiReport["removed"] ?? "")")
            }
        }
        report["midi"] = midi ? midiReport : ["skipped": "this build has no MIDI synthesizer"]

        await model.shutdown()
        report["phases"] = phases
        report["np2aIni"] = (try? String(contentsOf: folder.appending(path: "np2a.ini"), encoding: .utf8))
            .map { text in text.split(separator: "\n").filter { $0.hasPrefix("[") }.map(String.init) } ?? []
        return report
    }

    /// The recent images (DiskBookmark.opening(in:)): one opens at once in
    /// a mode it has been opened in, else the menus show the mode it was
    /// opened in as the item's secondary text and in its VoiceOver name,
    /// and opening it asks first (AppModel.openRecent(_:open:)); a CD-ROM
    /// image in PC-9801 mode, which has no CD-ROM drive, asks whatever it
    /// was opened in and offers only the switch. Reports the questions in
    /// English and Japanese and checks that the Japanese ones are
    /// translated.
    private static func recentImagesCheck(output: URL, failures: inout [String]) -> [String: Any] {
        var report: [String: Any] = [:]
        func fail(_ message: String) {
            failures.append("recentImages: \(message)")
        }
        func bookmark(_ name: String, kind: DiskImageKind = .floppy, _ machines: Set<CoreKind>) -> DiskBookmark {
            DiskBookmark(name: name, path: "/Users/Shared/PC-98/\(name)", kind: kind, data: Data(), machines: machines)
        }
        let entries: [(String, DiskBookmark)] = [
            ("pc9801 only", bookmark("Game.d88", [.pc9801])),
            ("pc9821 only", bookmark("Boot.hdm", [.pc9821])),
            ("both", bookmark("Both.d88", [.pc9801, .pc9821])),
            ("CD-ROM, pc9821", bookmark("Disc.iso", kind: .cdrom, [.pc9821])),
        ]
        let expected: [CoreKind: [RecentOpening]] = [
            .pc9821: [.asks(target: .pc9801, canOpenHere: true), .opens, .opens, .opens],
            .pc9801: [.opens, .asks(target: .pc9821, canOpenHere: true), .opens, .asks(target: .pc9821, canOpenHere: false)],
        ]
        let expectedSubtitles: [CoreKind: [String?]] = [
            .pc9821: ["PC-9801", nil, nil, nil],
            .pc9801: [nil, "PC-9821", nil, "PC-9821"],
        ]
        for current in CoreKind.allCases {
            let model = AppModel(preview: true, machineType: current)
            var rows: [String: Any] = [:]
            for (index, (label, entry)) in entries.enumerated() {
                let opening = entry.opening(in: current)
                let subtitle = model.recentSubtitle(entry)
                let name = model.recentAccessibilityLabel(entry)
                rows[label] = ["opening": "\(opening)", "subtitle": subtitle ?? "none", "accessibilityLabel": name,
                               "machines": CoreKind.allCases.filter { entry.machines.contains($0) }.map(\.rawValue)]
                if opening != expected[current]?[index] {
                    fail("\(label) in \(current.rawValue) mode: \(opening), not \(expected[current]?[index] as Any)")
                }
                if subtitle != expectedSubtitles[current]?[index] {
                    fail("\(label) in \(current.rawValue) mode: the menu's secondary text is \(subtitle ?? "none")")
                }
                // VoiceOver: the file name, and the mode the menu shows.
                if !name.hasPrefix(entry.name) || (subtitle.map { !name.contains($0) } ?? (name != entry.name)) {
                    fail("\(label) in \(current.rawValue) mode: the VoiceOver name is “\(name)”")
                }
            }
            report["entries in \(current.rawValue) mode"] = rows
        }

        for (current, image) in [(CoreKind.pc9821, entries[0].1), (.pc9801, entries[1].1), (.pc9801, entries[3].1)] {
            guard case .asks(let target, let canOpenHere) = image.opening(in: current) else { continue }
            let texts = AppModel.recentQuestion(name: image.name, target: target, current: current, canOpenHere: canOpenHere)
            var languages: [String: Any] = [:]
            for language in ["en", "ja"] {
                func text(_ resource: LocalizedStringResource) -> String {
                    var resource = resource
                    resource.locale = Locale(identifier: language)
                    return String(localized: resource)
                }
                let buttons = [text(texts.switchButton)] + (texts.openButton.map { [text($0)] } ?? [])
                languages[language] = ["title": text(texts.title), "message": text(texts.message), "buttons": buttons]
            }
            if let en = languages["en"] as? [String: Any], let ja = languages["ja"] as? [String: Any],
               (en["title"] as? String) == (ja["title"] as? String) || (en["message"] as? String) == (ja["message"] as? String) {
                fail("the question about \(image.name) is not translated into Japanese")
            }
            // A CD-ROM image in PC-9801 mode: the switch only, and why.
            if image.kind == .cdrom {
                let message = String(localized: texts.message)
                if texts.openButton != nil { fail("the question about a CD-ROM image in PC-9801 mode offers to open it there") }
                if !message.contains("CD-ROM") { fail("the question about a CD-ROM image does not say why: \(message)") }
            }
            report["question about \(image.name) in \(current.rawValue) mode"] = languages
        }
        return report
    }

    /// A configured hard disk image that has gone since it was chosen: the
    /// reset's core message ("IDE#0 file open error") becomes NP2A's alert,
    /// which names the slot and the file, says what happened and offers to
    /// choose the file again or to remove it (AppModel.notice(for:)).
    private static func hardDiskMessageCheck(_ session: EmulatorSession, base: URL,
                                             failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        let slot = DiskSlot.ide(0)
        let image = base.appending(path: "selftest-gone.hdi")
        do {
            let previous = try await session.hardDiskPath(slot)
            try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
            try await session.setHardDisk(slot, url: image)
            try FileManager.default.removeItem(at: image)
            while session.takePendingMessage() != nil {}
            try await session.reset()
            // The core's messages: polled here while the machine is paused,
            // by the emulation thread after a frame otherwise.
            var messages = try await session.perform { core -> [EmulatorMessage] in
                var messages: [EmulatorMessage] = []
                while let message = core.pollMessage() { messages.append(message) }
                return messages
            }
            for _ in 0..<10 where messages.isEmpty {
                try? await Task.sleep(for: .milliseconds(100))
                while let message = session.takePendingMessage() { messages.append(message) }
            }
            try await session.setHardDisk(slot, url: previous.map { URL(fileURLWithPath: $0) })
            report["core"] = messages.map { ["title": $0.title, "text": $0.text] }
            guard let message = messages.first(where: { CoreMessage($0) == .hardDiskNotOpened(slot, inUse: false) }) else {
                failures.append("hardDiskMessage: no \"IDE#0 file open error\" after a reset with a missing image: \(messages)")
                return report
            }
            let model = AppModel(preview: true)
            let problem = model.hardDiskProblem(slot, path: image.path)
            let notice = model.notice(for: message, hardDiskPath: image.path)
            report["problem"] = problem.map { "\($0)" } ?? "none"
            report["notice"] = ["title": notice.title, "message": notice.message, "isWarning": notice.isWarning,
                                "actions": notice.actions.map(\.title)]
            if problem != .notFound {
                failures.append("hardDiskMessage: the missing image's problem is \(String(describing: problem)), not notFound")
            }
            if notice.title == message.title || notice.title.isEmpty || !notice.isWarning {
                failures.append("hardDiskMessage: the alert keeps the core's title or is not a warning: \(notice.title)")
            }
            let slotName = DriveNames.slot(slot)
            if !notice.message.contains(image.lastPathComponent) || !notice.message.contains(slotName)
                || !notice.message.contains(HardDiskProblem.notFound.help) {
                failures.append("hardDiskMessage: the alert does not name the file and the slot or say why: \(notice.message)")
            }
            if notice.actions.count != 2 || !notice.actions[0].title.contains(image.lastPathComponent)
                || !notice.actions[1].title.contains(slotName) {
                failures.append("hardDiskMessage: the alert offers \(notice.actions.map(\.title)), not Choose and Remove")
            }
        } catch {
            failures.append("hardDiskMessage: \(error)")
        }
        return report
    }

    /// The Board Options sheet of every sound board that has options, hosted
    /// as the sheet would be: 560 pt wide, as tall as its settings up to its
    /// limit (a board with more settings gets a taller sheet, the tallest
    /// stays within the limit), and at the same size over several layout
    /// passes (it measures its settings once and does not keep following
    /// them).
    private static func boardSheetsCheck(_ session: EmulatorSession, failures: inout [String]) async -> [String: Any] {
        let model = AppModel(preview: true)
        await model.settingsEditor.load(session)
        var report: [String: Any] = [:]
        var heights: [UInt8: CGFloat] = [:]
        for board in SoundBoard.all
        where !BoardSection.sections(forBoard: board.id).allSatisfy({ $0.keys.isEmpty }) {
            let hosting = NSHostingView(rootView: BoardOptionsSheet(editor: model.settingsEditor, boardID: board.id))
            let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 560, height: 300), styleMask: [.titled],
                                  backing: .buffered, defer: true)
            window.isReleasedWhenClosed = false
            window.isRestorable = false
            window.contentView = hosting
            var measured: [CGSize] = []
            for _ in 0..<3 {
                for _ in 0..<8 {
                    hosting.layoutSubtreeIfNeeded()
                    window.layoutIfNeeded()
                    try? await Task.sleep(for: .milliseconds(25))
                }
                measured.append(hosting.fittingSize)
            }
            window.contentView = nil
            window.close()
            let name = String(format: "%02X ", board.id) + board.name
            report[name] = measured.map { [$0.width, $0.height] }
            guard let size = measured.last else { continue }
            heights[board.id] = size.height
            if measured.contains(where: { abs($0.height - size.height) > 0.5 || abs($0.width - size.width) > 0.5 }) {
                failures.append("boardSheets \(name): the size changes between layouts \(measured)")
            }
            if abs(size.width - 560) > 0.5 {
                failures.append("boardSheets \(name): \(size.width) pt wide, not 560")
            }
            // The settings at most 560 pt, the title and the buttons less
            // than 160 pt.
            if size.height > 720 {
                failures.append("boardSheets \(name): \(size.height) pt tall")
            }
        }
        // More settings, a taller sheet: the 86 alone (one section) against
        // the 86 + 118 + Sound Blaster 16 (or the 86 + 118 where this build
        // has no Sound Blaster 16).
        let single = heights[0x04]
        let triple = heights[0x46] ?? heights[0x68]
        if let single, let triple, single >= triple {
            failures.append("boardSheets: the PC-9801-86 sheet (\(single) pt) is not shorter than the combined board's (\(triple) pt)")
        }
        if let single, single >= 560 {
            failures.append("boardSheets: the PC-9801-86 sheet is \(single) pt tall, not sized to its settings")
        }
        return report
    }

    /// The Advanced pane: one row for every setting it owns or shows (the
    /// pane's core keys and SettingsPane.advancedAlsoShows, as far as this
    /// build has them), each with a title and a description in English and
    /// Japanese; no row for a setting it does not show.
    private static func settingsAdvancedCheck(kind: CoreKind, failures: inout [String]) -> [String: Any] {
        let expected = Set((SettingsPane.advanced.coreKeys + SettingsPane.advancedAlsoShows)
            .filter { EmulatorCore.settingInfo($0, kind: .pc9821) != nil })
        let listed = AdvancedCatalog.keys.filter { EmulatorCore.settingInfo($0, kind: .pc9821) != nil }
        var problems: [String] = []
        for key in expected.subtracting(listed).sorted() {
            problems.append("\(key): no row")
        }
        for key in Set(listed).subtracting(expected).sorted() {
            problems.append("\(key): a row for a setting the pane does not own or show")
        }
        if listed.count != Set(listed).count {
            problems.append("a setting has two rows")
        }
        let catalog = CoreCatalog(kind)
        let shared = AdvancedSearch(SettingsScope.shared.title)
        let current = AdvancedSearch(kind.displayName)
        let other = AdvancedSearch(kind.other.displayName)
        if !shared.matches("READONLY", "READONLY", scope: .shared) {
            problems.append("the shared filter does not find app preferences")
        }
        var translated = 0
        for key in listed {
            guard let entry = AdvancedCatalog.entry(key, in: kind) else {
                problems.append("\(key): no title or description")
                continue
            }
            let live = catalog.availability(of: key) == .live
            if shared.matches(entry, in: catalog) || current.matches(entry, in: catalog) != live
                || other.matches(entry, in: catalog) == live {
                problems.append("\(key): filtering on a scope does not match its label")
            }
            for (what, resource) in [("title", entry.titleResource), ("description", entry.descriptionResource)] {
                var english = resource
                english.locale = Locale(identifier: "en")
                var japanese = resource
                japanese.locale = Locale(identifier: "ja")
                let en = String(localized: english)
                let ja = String(localized: japanese)
                if en.isEmpty { problems.append("\(key): empty English \(what)") }
                if ja.isEmpty || ja == en { problems.append("\(key): no Japanese \(what)") } else { translated += 1 }
                if kind == .pc9801 && live &&
                   (en.contains("IDE") || ja.contains("IDE")) {
                    problems.append("\(key): a PC-9801 control refers to IDE")
                }
            }
        }
        failures += problems.map { "settingsAdvanced: \($0)" }
        return ["rows": listed.count, "expected": expected.count, "translatedTexts": translated, "problems": problems]
    }

    /// The Settings window on screens of three heights (the main screen's
    /// visible area, a 13-inch laptop's of about 800 points, and 700 for a
    /// larger text size): for every pane, opened with its top 271 points
    /// below the top of the visible area (where the GUI pass found it), the
    /// window must lie on the visible area and its height within it less the
    /// margins, and the pane's footer (Restore Defaults) inside the window.
    private static func settingsPanesCheck(_ session: EmulatorSession, output: URL, failures: inout [String]) async -> [String: Any] {
        let model = AppModel(preview: true, machineType: session.kind)
        await model.settingsEditor.load(session)
        model.previewRSStatus = session.rsStatus
        model.preferences.rsBackend = session.rsStatus?.requested ?? .automatic
        let layout = SettingsWindowLayout.shared
        let router = SettingsRouter.shared
        let savedSelection = router.selection
        let savedSearch = router.advancedSearch
        defer {
            layout.visibleFrameOverride = nil
            router.selection = savedSelection
            router.advancedSearch = savedSearch
        }
        let main = NSScreen.main?.visibleFrame ?? CGRect(x: 0, y: 0, width: 1920, height: 1055)
        var screens: [(String, CGRect)] = [
            ("main", main),
            ("13-inch", CGRect(x: 0, y: 0, width: 1470, height: 800)),
            ("large text", CGRect(x: 0, y: 0, width: 1280, height: 700)),
        ]
        // Checks that need the Debug build's layout overrides; a Release
        // build lists them as skipped.
        #if DEBUG
        let skipped: [String] = []
        // Every pane at its whole height (none scrolls): the window follows
        // the pane exactly, as for a pane shorter than the screen allows.
        screens.append(("whole panes", CGRect(x: 0, y: 0, width: 1920, height: 6000)))
        defer { layout.maxPaneHeightOverride = nil }
        #else
        let skipped = ["whole panes", "whole panes, both MPUs", "main, both MPUs"]
        #endif
        var results: [[String: Any]] = []
        var maxPaneHeights: [String: Double] = [:]
        var devicesWholeHeight: CGFloat?
        var accessibility: [String: Any] = [:]
        // Shows the pane in the window, then checks the window against the
        // visible area and the footer against both.
        func check(_ pane: SettingsPane, in window: NSWindow, hosting: NSView, screen name: String,
                   visible: CGRect) async -> (entry: [String: Any], problems: [String]) {
            // A new pane's footer registers when it appears; the shown
            // pane's footer has already.
            if router.selection != pane { layout.footerView = nil }
            window.setFrameTopLeftPoint(NSPoint(x: visible.minX + 100, y: visible.maxY - 271))
            router.selection = pane
            // Until the pane's footer is in the window, for up to 3 s.
            for step in 0..<120 {
                hosting.layoutSubtreeIfNeeded()
                window.layoutIfNeeded()
                try? await Task.sleep(for: .milliseconds(25))
                if step >= 12, layout.footerView?.window === window { break }
            }
            // The observer's move happens on resize; make sure of it.
            layout.keepOnScreen(window)
            let frame = window.frame
            var entry: [String: Any] = [
                "screen": name, "pane": pane.rawValue,
                "window": [frame.minX, frame.minY, frame.width, frame.height],
                "paneHeight": layout.paneHeight,
            ]
            var problems: [String] = []
            if !visible.insetBy(dx: -0.5, dy: -0.5).contains(frame) {
                problems.append("window \(frame) not inside the visible area \(visible)")
            }
            if frame.height > visible.height - 2 * SettingsWindowLayout.margin + 0.5 {
                problems.append("window \(Int(frame.height)) pt tall on a \(Int(visible.height)) pt screen")
            }
            if let view = layout.footerView, view.window === window, !view.isHiddenOrHasHiddenAncestor {
                // In the window's coordinates, against the part of the
                // window that is not under the title bar or toolbar.
                let footer = view.convert(view.bounds, to: nil)
                let content = window.contentLayoutRect
                entry["footer"] = [footer.minX, footer.minY, footer.width, footer.height]
                entry["content"] = [content.minX, content.minY, content.width, content.height]
                if footer.isEmpty || !content.insetBy(dx: -0.5, dy: -0.5).contains(footer) {
                    problems.append("footer \(footer) outside the window content \(content)")
                }
                let onScreen = window.convertToScreen(footer)
                if !visible.insetBy(dx: -0.5, dy: -0.5).contains(onScreen) {
                    problems.append("footer \(onScreen) off the visible area \(visible)")
                }
            } else {
                problems.append("no footer laid out")
            }
            if layout.paneHeight <= 0 { problems.append("pane height 0") }
            entry["problems"] = problems
            return (entry, problems)
        }
        for (name, visible) in screens {
            layout.visibleFrameOverride = visible
            #if DEBUG
            layout.maxPaneHeightOverride = name == "whole panes" ? 5000 : nil
            #endif
            let window = NSWindow(contentRect: NSRect(x: visible.minX + 100, y: visible.minY, width: 680, height: 400),
                                  styleMask: [.titled, .closable], backing: .buffered, defer: true)
            window.isReleasedWhenClosed = false
            window.isRestorable = false
            let hosting = NSHostingView(rootView: SettingsView(model: model))
            window.contentView = hosting
            for pane in SettingsPane.allCases {
                let (entry, problems) = await check(pane, in: window, hosting: hosting, screen: name, visible: visible)
                failures += problems.map { "settingsPanes \(name) \(pane.rawValue): \($0)" }
                results.append(entry)
                if name == "whole panes" && pane == .devices { devicesWholeHeight = layout.paneHeight }
                // The pane is an element named after it, and the Advanced
                // search field has a label (when the accessibility tree of a
                // window that is not on screen is built at all).
                if name == "main" {
                    if pane == .devices || pane == .machine,
                       let bitmap = hosting.bitmapImageRepForCachingDisplay(in: hosting.bounds) {
                        hosting.cacheDisplay(in: hosting.bounds, to: bitmap)
                        try? bitmap.representation(using: .png, properties: [:])?.write(to: output.appending(path: "\(pane.rawValue).png"))
                    }
                    let labels = Self.accessibilityLabels(of: hosting)
                    var found: [String: Bool] = ["pane": labels.contains(pane.title)]
                    if pane == .advanced {
                        found["search"] = labels.contains(String(localized: "Search the Advanced settings"))
                    }
                    accessibility[pane.rawValue] = labels.isEmpty ? "no accessibility tree" as Any : found as Any
                    if !labels.isEmpty, found.values.contains(false) {
                        failures.append("settingsPanes accessibility \(pane.rawValue): \(found)")
                    }
                }
            }
            maxPaneHeights[name] = layout.maxPaneHeight
            window.contentView = nil
            window.close()
        }
        // The Advanced pane searched down to one row, letter by letter: the
        // pane keeps the height it had before the search, so that the window
        // does not change size while typing; the search field's bar stays
        // above the rows.
        do {
            let visible = main
            layout.visibleFrameOverride = visible
            #if DEBUG
            layout.maxPaneHeightOverride = nil
            #endif
            let window = NSWindow(contentRect: NSRect(x: visible.minX + 100, y: visible.minY, width: 680, height: 400),
                                  styleMask: [.titled, .closable], backing: .buffered, defer: true)
            window.isReleasedWhenClosed = false
            window.isRestorable = false
            let hosting = NSHostingView(rootView: SettingsView(model: model))
            window.contentView = hosting
            router.advancedSearch = ""
            _ = await check(.advanced, in: window, hosting: hosting, screen: "main, before the search", visible: visible)
            let before = (pane: layout.paneHeight, window: window.frame.height)
            var heights: [Double] = []
            var (entry, problems): ([String: Any], [String]) = ([:], [])
            for prefix in ["M", "MO", "MOD", "MODELNUM", "zzzz"] {
                router.advancedSearch = prefix
                (entry, problems) = await check(.advanced, in: window, hosting: hosting, screen: "main, searched",
                                                visible: visible)
                heights.append(window.frame.height)
                if abs(layout.paneHeight - before.pane) > 0.5 || abs(window.frame.height - before.window) > 0.5 {
                    problems.append("searching \(prefix) changed the pane from \(before.pane) to \(layout.paneHeight) pt, "
                                    + "the window from \(before.window) to \(window.frame.height) pt")
                    break
                }
            }
            entry["windowHeights"] = heights
            entry["search"] = router.advancedSearch
            entry["problems"] = problems
            failures += problems.map { "settingsPanes main, searched advanced: \($0)" }
            results.append(entry)
            router.advancedSearch = ""
            window.contentView = nil
            window.close()
        }
        #if DEBUG
        // Devices with both MIDI boards on: the rows that come with them (the
        // S-MPU's, the shared port and interrupt notes) count in the pane's
        // height, at its whole height and on the main screen.
        do {
            var settings = model.settingsEditor.settings
            settings[bool: "USEMPU98"] = true
            settings[bool: "USE_SMPU"] = true
            model.settingsEditor.load(settings)
            var wholeHeight: CGFloat?
            for (name, visible) in [("whole panes, both MPUs", CGRect(x: 0, y: 0, width: 1920, height: 6000)),
                                    ("main, both MPUs", main)] {
                layout.visibleFrameOverride = visible
                layout.maxPaneHeightOverride = wholeHeight == nil ? 5000 : nil
                let window = NSWindow(contentRect: NSRect(x: visible.minX + 100, y: visible.minY, width: 680, height: 400),
                                      styleMask: [.titled, .closable], backing: .buffered, defer: true)
                window.isReleasedWhenClosed = false
                window.isRestorable = false
                // Shown first, as a window opened on it: its footer registers
                // when it moves into the window.
                layout.footerView = nil
                router.selection = .devices
                let hosting = NSHostingView(rootView: SettingsView(model: model))
                window.contentView = hosting
                var (entry, problems) = await check(.devices, in: window, hosting: hosting, screen: name, visible: visible)
                if let whole = wholeHeight {
                    let expected = min(whole, layout.maxPaneHeight)
                    if abs(layout.paneHeight - expected) > 0.5 {
                        problems.append("pane \(layout.paneHeight) pt, not \(expected) (its whole height \(whole) "
                                        + "or the most the screen allows)")
                    }
                } else {
                    wholeHeight = layout.paneHeight
                    if let plain = devicesWholeHeight, layout.paneHeight <= plain + 44 {
                        problems.append("pane \(layout.paneHeight) pt with both MPUs, \(plain) pt without: "
                                        + "it does not grow with their rows")
                    }
                }
                entry["problems"] = problems
                failures += problems.map { "settingsPanes \(name) devices: \($0)" }
                results.append(entry)
                window.contentView = nil
                window.close()
            }
            layout.maxPaneHeightOverride = nil
        }
        #endif
        return ["checks": results.count, "maxPaneHeights": maxPaneHeights, "chrome": layout.chrome,
                "accessibility": accessibility, "results": results, "skippedDebugOnly": skipped]
    }

    /// The default selection is a preview. Neither opening the sheet nor
    /// rendering all the proposed changes may edit a running machine.
    private static func captureRSDefaults(model: AppModel, output: URL, failures: inout [String]) async {
        let editor = model.settingsEditor
        let original = editor.settings
        let window = NSWindow(contentRect: .zero, styleMask: [.titled], backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        window.isRestorable = false
        defer { window.contentView = nil; window.close() }
        for (language, restore) in [("ja", false), ("ja", true), ("en", true)] {
            let sheet = RSWindows2000Sheet(model: model, editor: editor, selection: .init(restoreDefaults: restore))
                .environment(\.locale, Locale(identifier: language))
                .background(Color(nsColor: .windowBackgroundColor))
            let view = NSHostingView(rootView: sheet)
            window.contentView = view
            window.setContentSize(view.fittingSize)
            window.makeFirstResponder(nil)
            view.layoutSubtreeIfNeeded()
            try? await Task.sleep(for: .milliseconds(100))
            view.layoutSubtreeIfNeeded()
            guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else {
                failures.append("Could not render Windows 2000 defaults (\(language))")
                continue
            }
            view.cacheDisplay(in: view.bounds, to: bitmap)
            let url = output.appending(path: restore ? "rs-defaults-\(language).png" : "rs-setup-\(language).png")
            try? bitmap.representation(using: .png, properties: [:])?.write(to: url)
        }
        if editor.settings != original || model.preferences.rsBackend != .portable {
            failures.append("Windows 2000 preview changed settings before Apply")
        }
    }

    /// Inspect new, unopened sheets. A floppy or a format that cannot
    /// omit the IPL must never offer the installer option.
    private static func newDiskSheetCheck(_ kind: CoreKind, output: URL, failures: inout [String]) async -> [String: Any] {
        let model = AppModel(preview: true, machineType: kind)
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 440, height: 400),
                              styleMask: [.titled], backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        window.isRestorable = false
        defer {
            window.contentView = nil
            window.close()
        }
        // An offscreen window may have no accessibility tree. Render
        // the same sheet twice with just the boot option changed.
        func render(_ sheet: NewDiskSheet) async -> NSBitmapImageRep? {
            let view = NSHostingView(rootView: sheet)
            window.contentView = view
            window.setContentSize(view.fittingSize)
            window.makeFirstResponder(nil)
            view.layoutSubtreeIfNeeded()
            try? await Task.sleep(for: .milliseconds(50))
            view.layoutSubtreeIfNeeded()
            guard let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds),
                  let bytes = bitmap.bitmapData else { return nil }
            memset(bytes, 0, bitmap.bytesPerRow * bitmap.pixelsHigh)
            view.cacheDisplay(in: view.bounds, to: bitmap)
            return bitmap
        }
        var results: [String: String] = [:]
        for format in [nil] + NewHardDiskFormat.allCases.map(Optional.some) {
            let name = format?.rawValue ?? "floppy"
            model.newDiskKind = format == nil ? .floppy : .hardDisk
            let disk = format ?? .nhd
            guard let initial = await render(NewDiskSheet(model: model, hardDiskFormat: disk)),
                  let enabled = await render(NewDiskSheet(model: model, hardDiskFormat: disk, emptyBootSector: true)) else {
                failures.append("newDiskSheet \(name): could not capture the sheet")
                continue
            }
            if format == .nhd {
                try? initial.representation(using: .png, properties: [:])?.write(to: output.appending(path: "new-disk.png"))
            }
            let changed = !sameBitmaps(initial, enabled)
            if changed != (format == .nhd || format == .hdi) {
                failures.append("newDiskSheet \(name): check visibility and initial state of the boot sector option")
            }
            results[name] = changed ? "off by default" : "hidden"
        }
        return results
    }

    /// The first element in view's accessibility tree labelled label.
    private static func accessibilityElement(labelled label: String, in view: NSView) -> AnyObject? {
        func walk(_ element: AnyObject, depth: Int) -> AnyObject? {
            guard depth < 40 else { return nil }
            if element.accessibilityLabel?() == label { return element }
            for child in element.accessibilityChildren?() ?? [] {
                if let found = walk(child as AnyObject, depth: depth + 1) { return found }
            }
            return nil
        }
        return walk(view, depth: 0)
    }

    /// The first segmented control in view.
    private static func segmentedControl(in view: NSView) -> NSSegmentedControl? {
        if let control = view as? NSSegmentedControl { return control }
        for subview in view.subviews {
            if let control = segmentedControl(in: subview) { return control }
        }
        return nil
    }

    /// The PC-9801 machine's CPU type set to the V30 (DIP switch SW3-8)
    /// enables Settings > Machine's Restore Defaults, which sets the 80286
    /// again (item 13 of the GUI pass), and the status bar's mode badge has
    /// a VoiceOver name (item 18). Both in views of their own, through the
    /// accessibility tree when it is built for a window not on screen.
    private static func machineControlsCheck(failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        func fail(_ message: String) {
            failures.append("machineControls: \(message)")
        }
        let model = AppModel(preview: true, machineType: .pc9801)
        let editor = MachineSettingsEditor(kind: .pc9801)
        editor.load(MachineSettings(kind: .pc9801))
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 200), styleMask: [.titled],
                              backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        window.isRestorable = false
        defer {
            window.contentView = nil
            window.close()
        }
        let hosting = NSHostingView(rootView: VStack {
            SettingsPaneFooter(pane: .machine, model: model, editor: editor)
            MachineTypeItem(name: CoreKind.pc9801.displayName)
        })
        window.contentView = hosting
        func restoreEnabled() async -> Bool? {
            hosting.layoutSubtreeIfNeeded()
            try? await Task.sleep(for: .milliseconds(150))
            hosting.layoutSubtreeIfNeeded()
            return accessibilityElement(labelled: String(localized: "Restore Defaults"), in: hosting)
                .flatMap { $0.isAccessibilityEnabled?() }
        }
        let atDefaults = await restoreEnabled()
        editor.settings.selectsV30 = true
        let withV30 = await restoreEnabled()
        let logic = SettingsPane.machine.isAtDefaults(editor.settings, model.preferences)
        editor.restoreDefaults(.machine, preferences: model.preferences)
        report["restoreDefaults"] = [
            "enabledAtDefaults": atDefaults.map { $0 as Any } ?? "no accessibility tree",
            "enabledWithTheV30": withV30.map { $0 as Any } ?? "no accessibility tree",
            "atDefaultsWithTheV30": logic, "v30AfterRestore": editor.settings.selectsV30,
        ]
        if logic || withV30 == false { fail("Restore Defaults is disabled with the V30") }
        if atDefaults == true { fail("Restore Defaults is enabled at the defaults") }
        if editor.settings.selectsV30 { fail("Restore Defaults leaves the V30") }
        let badge = String(localized: "Machine mode: \(CoreKind.pc9801.displayName)",
                           comment: "VoiceOver label of the status bar's mode badge. Argument: PC-9821 or PC-9801")
        let labels = accessibilityLabels(of: hosting)
        report["badgeLabel"] = labels.isEmpty ? "no accessibility tree" : labels.contains(badge) ? badge : "missing"
        if !labels.isEmpty, !labels.contains(badge) {
            failures.append("machineControls: the mode badge has no VoiceOver name “\(badge)”")
        }
        return report
    }

    /// The accessibility labels in view's accessibility tree.
    private static func accessibilityLabels(of view: NSView) -> Set<String> {
        var labels = Set<String>()
        func walk(_ element: AnyObject, depth: Int) {
            guard depth < 40 else { return }
            if let label = element.accessibilityLabel?(), !label.isEmpty {
                labels.insert(label)
            }
            for child in element.accessibilityChildren?() ?? [] {
                walk(child as AnyObject, depth: depth + 1)
            }
        }
        walk(view, depth: 0)
        return labels
    }

    /// View > Hide Status Bar (⌘/) does nothing in full screen, where the
    /// bar is not shown: choosing it there leaves the windowed preference
    /// alone, and in a window it shows or hides the bar. (The item is also
    /// disabled in full screen, but SwiftUI updates menu items only for an
    /// open scene, and the self-test has none: its enabled state is
    /// reported, not checked.)
    private static func menuCheck(output: URL, failures: inout [String]) async -> [String: Any] {
        guard let model = appModel else { return ["statusBarItem": "no app model"] }
        func item() -> NSMenuItem? {
            NSApp.mainMenu?.update()
            for top in NSApp.mainMenu?.items ?? [] {
                top.submenu?.update()
                if let found = top.submenu?.items.first(where: {
                    $0.keyEquivalent == "/" && $0.keyEquivalentModifierMask == .command
                }) {
                    return found
                }
            }
            return nil
        }
        guard let found = item() else {
            failures.append("menus: no ⌘/ item in the main menu")
            return ["statusBarItem": "not found"]
        }
        let diagnostics: [String: Any] = [
            "title": found.title, "autoenables": found.menu?.autoenablesItems ?? false,
            "action": found.action.map(NSStringFromSelector) ?? "none",
            "target": found.target.map { String(describing: type(of: $0)) } ?? "none",
        ]
        func choose() async {
            guard let item = item(), let menu = item.menu else { return }
            menu.performActionForItem(at: menu.index(of: item))
            try? await Task.sleep(for: .milliseconds(100))
        }
        let wasFullScreen = model.isFullScreen
        let shown = model.preferences.showsStatusBar
        model.isFullScreen = true
        try? await Task.sleep(for: .milliseconds(200))
        let enabledInFullScreen = item()?.isEnabled ?? true
        await choose()
        let changedInFullScreen = model.preferences.showsStatusBar != shown
        model.isFullScreen = false
        try? await Task.sleep(for: .milliseconds(200))
        await choose()
        let changedInWindow = model.preferences.showsStatusBar != shown
        model.preferences.showsStatusBar = shown
        model.isFullScreen = wasFullScreen
        if changedInFullScreen { failures.append("menus: Hide Status Bar changed the preference in full screen") }
        if !changedInWindow { failures.append("menus: Hide Status Bar did nothing in a window") }
        var report: [String: Any] = [
            "statusBarItemChangesPreferenceInFullScreen": changedInFullScreen,
            "statusBarItemChangesPreferenceInWindow": changedInWindow,
            "statusBarItemEnabledInFullScreen (not checked)": enabledInFullScreen, "item": diagnostics,
        ]

        // Every item of the main menu, its submenus included.
        func allItems() -> [NSMenuItem] {
            NSApp.mainMenu?.update()
            var items: [NSMenuItem] = []
            func walk(_ menu: NSMenu) {
                menu.update()
                for item in menu.items {
                    items.append(item)
                    if let submenu = item.submenu { walk(submenu) }
                }
            }
            if let main = NSApp.mainMenu { walk(main) }
            return items
        }
        // Drives: the Settings item is named for what it opens, and the CD
        // unit has its own section (when the machine has one).
        let driveSettings = String(localized: "Drive Settings…")
        let items = allItems()
        let helpTitle = String(localized: "NP2A-RS Help")
        let help = items.first { $0.title == helpTitle }
        report["helpItem"] = help != nil
        if help == nil { failures.append("menus: no \(helpTitle) item") }
        // Render the whole guide without opening the help window. This also
        // exercises the translated strings and text wrapping in the app.
        let guide = NSHostingView(rootView: QuickStartView(model: model).content
            .frame(width: 560).background(Color(nsColor: .windowBackgroundColor)))
        let size = guide.fittingSize
        guide.setFrameSize(size)
        guide.layoutSubtreeIfNeeded()
        report["helpHeight"] = size.height
        if size.height < 200 || size.width != 560 { failures.append("help: unexpected size \(size)") }
        if let bitmap = guide.bitmapImageRepForCachingDisplay(in: guide.bounds) {
            guide.cacheDisplay(in: guide.bounds, to: bitmap)
            try? bitmap.representation(using: .png, properties: [:])?.write(to: output.appending(path: "help.png"))
        }
        // Machine > MIDI Panic (NP2kai's Device > MIDI panic).
        let midiPanic = String(localized: "MIDI Panic")
        report["midiPanicItem"] = items.contains { $0.title == midiPanic }
        if !items.contains(where: { $0.title == midiPanic }) {
            failures.append("menus: no \(midiPanic) item")
        }
        report["driveSettingsItem"] = items.contains { $0.title == driveSettings }
        report["cdROMSectionHeader"] = items.contains { $0.isSectionHeader && $0.title == "CD-ROM" }
        if !items.contains(where: { $0.title == driveSettings }) {
            failures.append("menus: no \(driveSettings) item")
        }
        // File > Import Settings… and Export Settings….
        let settingsFileTitles = [String(localized: "Import Settings…"), String(localized: "Export Settings…")]
        report["settingsFileItems"] = settingsFileTitles.filter { title in items.contains { $0.title == title } }
        for title in settingsFileTitles where !items.contains(where: { $0.title == title }) {
            failures.append("menus: no \(title) item")
        }
        // Machine > Kana Lock carries a checkmark while the lock is on. As
        // with the enabled state above, SwiftUI updates the item only for
        // an open scene: its state is reported, not checked.
        let kanaTitle = String(localized: "Kana Lock")
        let keyboard = model.input.keyboard
        let wasOn = keyboard.kanaLock
        keyboard.setKanaLock(true)
        try? await Task.sleep(for: .milliseconds(200))
        let stateOn = allItems().first { $0.title == kanaTitle }?.state
        keyboard.setKanaLock(false)
        try? await Task.sleep(for: .milliseconds(200))
        let stateOff = allItems().first { $0.title == kanaTitle }?.state
        keyboard.setKanaLock(wasOn)
        report["kanaLockItem (not checked)"] = ["on": stateOn.map { $0 == .on } as Any,
                                                "off": stateOff.map { $0 == .on } as Any]
        if stateOn == nil {
            failures.append("menus: no \(kanaTitle) item")
        }
        // Machine > Send Key: the items whose names do not say it all have
        // their help as a tooltip and as accessibility help (VoiceOver).
        var sendKeyHelp: [String: Any] = [:]
        for title in ["CTRL+GRPH+DEL", "CTRL+SHIFT+ESC", "_"] {
            guard let item = items.first(where: { $0.title == title }) else {
                failures.append("menus: no Send Key > \(title) item")
                continue
            }
            let tip = item.toolTip ?? ""
            let help = item.accessibilityHelp() ?? ""
            sendKeyHelp[title] = ["toolTip": tip, "accessibilityHelp": help, "menu": item.menu?.title ?? ""]
            if tip.isEmpty || help != tip {
                failures.append("menus: Send Key > \(title): tooltip “\(tip)”, accessibility help “\(help)”")
            }
        }
        report["sendKeyHelp"] = sendKeyHelp
        return report
    }

    /// MIDI through the built-in synthesizer, on the session's machine, with
    /// a SoundFont made by GeneratedSoundFont (the app ships none and the
    /// self-test reads none of the Mac's): the SoundFont loads through the
    /// two-phase path the app uses (EmulatorSession.setSoundFont, remembered
    /// by a SoundFontStore of its own), notes sent through the MPU-PC98II's
    /// ports (np2a_debug_io_out8) sound and light the MIDI lamp, a held note
    /// sounds again after a state load (the note was released after the
    /// save), Settings > Devices' Restore Defaults keeps the SoundFont, MIDI
    /// Panic silences the ports, and removing the SoundFont leaves MIDI
    /// silent. Turns the MPU-PC98II on (with a reset) if it is off, and off
    /// again afterwards.
    private static func midiCheck(_ session: EmulatorSession, output: URL, failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        func fail(_ message: String) {
            failures.append("midi: \(message)")
        }
        guard EmulatorCore.hasFeature(.midi, kind: session.kind) else {
            report["skipped"] = "this build has no MIDI synthesizer (NP2A_MIDI=0)"
            return report
        }
        let font = output.appending(path: "selftest-generated.sf2")
        let state = output.appending(path: "selftest-midi.np2s")
        do {
            try GeneratedSoundFont.data(name: "NP2A Self-Test").write(to: font)
        } catch {
            fail("cannot write the generated SoundFont: \(error.localizedDescription)")
            return report
        }
        defer {
            try? FileManager.default.removeItem(at: font)
            try? FileManager.default.removeItem(at: state)
        }
        let store = SoundFontStore(defaults: MemoryPreferenceStore(), keyPrefix: "NP2A-selftest")
        let sampler = StatusBarSampler()
        let samplerTask = Task { @MainActor in
            await sampler.run(session: session, keyboard: KeyboardController(mapping: KeyMapping(layout: .jis)))
        }
        defer { samplerTask.cancel() }

        func send(_ bytes: [UInt8]) async throws {
            try await session.perform { core in
                try core.debugOut8(port: 0xe0d2, value: 0x3f)  // UART mode
                for byte in bytes {
                    try core.debugOut8(port: 0xe0d0, value: byte)
                }
            }
        }
        /// Runs the machine for a moment: the output's peak (before the
        /// mute) and the voices sounding at the end.
        func listen(_ name: String) async -> [String: Any] {
            _ = session.audio?.takeIntervalPeak()
            session.resume()
            try? await Task.sleep(for: .milliseconds(400))
            let peak = Double(session.audio?.takeIntervalPeak() ?? 0) / 32768
            session.pause()
            let voices = (try? await session.midiStatus().activeVoices) ?? -1
            return ["peak": peak, "activeVoices": voices]
        }

        do {
            var turnedOn = false
            if !(try await session.midiStatus().boards.contains(.mpu98II)) {
                try await session.setSetting("USEMPU98", to: "true")
                try await session.reset()
                turnedOn = true
            }
            report["boardTurnedOn"] = turnedOn
            let quiet = await listen("before")
            report["beforeSoundFont"] = quiet

            // Choose: opened off the emulation thread, installed between two
            // frames.
            let started = ContinuousClock.now
            let status = try await session.setSoundFont(font)
            store.adopt(font, accessStarted: false)
            report["loadSeconds"] = seconds(ContinuousClock.now - started)
            report["loaded"] = ["state": "\(status.soundFont)", "name": status.name, "presets": status.presetCount,
                                "ports": status.ports.map { "\($0)" }.sorted(), "storePath": store.path]
            if status.soundFont != .loaded || status.name != "NP2A Self-Test" || !status.ports.contains(.mpu98II) {
                fail("the generated SoundFont did not load: \(status.soundFont), “\(status.name)”, ports \(status.ports)")
            }
            if store.path != font.path(percentEncoded: false) { fail("the store remembers \(store.path)") }
            let display = MIDIDisplay(summary: MIDISummary(status), fileName: store.fileName, fileSize: store.fileSize)
            if display.state != .loaded || display.fileName != font.lastPathComponent || display.fileSize == nil {
                fail("Settings would show \(display)")
            }

            // Notes: A4 held, on channel 1 (program 0) of the MPU-PC98II.
            try await send([0xc0, 0x00, 0x90, 69, 0x64])
            let sounding = await listen("note")
            report["note"] = sounding
            if (sounding["activeVoices"] as? Int ?? 0) < 1 || (sounding["peak"] as? Double ?? 0) <= 0 {
                fail("MIDI is silent after a note-on: \(sounding)")
            }
            try? await Task.sleep(for: .milliseconds(150))
            report["lampSeen"] = sampler.midiLampSeen
            if !sampler.midiLampSeen { fail("the status bar's MIDI lamp never lit") }

            // Exercise the mixer's binding and both presets with a held note.
            // A guest can also be playing FM, so check the MIDI gain directly.
            let editor = MachineSettingsEditor(kind: session.kind)
            await editor.load(session)
            let original = editor.settings
            let slider = editor.double("volume_V")
            var gains: [String: Float] = [:]
            for level in [0, 128, 64] {
                slider.wrappedValue = Double(level)
                let written = try await editor.commit(to: session, save: false)
                let gain = try await session.perform { try $0.debugMIDI().gain }
                gains[String(level)] = gain
                if gain != Float(level) / 128 || written.contains(where: { $0 != "volume_V" }) {
                    fail("MIDI level \(level) gave gain \(gain) and changed \(written)")
                }
            }
            report["mixerGains"] = gains
            for (ssg, pcm) in [(64, 64), (25, 90)] {
                slider.wrappedValue = 128
                editor.applyMixerPreset(ssg: ssg, pcm: pcm)
                if slider.wrappedValue != 64 || editor.settings.fmVolume != 64 {
                    fail("the mixer preset did not centre MIDI and FM")
                }
            }
            editor.settings = original
            _ = try await editor.commit(to: session, save: false)

            // A state with the note held; the note released; the state
            // loaded: the note sounds again.
            try await session.saveState(to: state)
            try await send([0x80, 69, 0x00])
            let released = await listen("released")
            report["released"] = released
            if (released["activeVoices"] as? Int ?? 1) != 0 { fail("the note still sounds after its note-off: \(released)") }
            try await session.loadState(from: state)
            let restored = try await session.perform { try $0.debugMIDIState() }
            let loaded = await listen("after load")
            report["afterStateLoad"] = loaded.merging(["restore": "\(restored.units[0].restore)",
                                                       "heldKeys": restored.units[0].heldKeys,
                                                       "restruck": restored.units[0].restruck]) { a, _ in a }
            if restored.units[0].restore != .sameSoundFont || restored.units[0].heldKeys != 1 {
                fail("the state load restored \(restored.units[0].restore) with \(restored.units[0].heldKeys) held keys")
            }
            if (loaded["activeVoices"] as? Int ?? 0) < 1 || (loaded["peak"] as? Double ?? 0) <= 0 {
                fail("MIDI is silent after the state load: \(loaded)")
            }

            // Settings > Devices' Restore Defaults keeps the SoundFont (one
            // for both machine types, not machine configuration).
            await editor.load(session)
            let preferences = AppPreferences(store: MemoryPreferenceStore())
            editor.restoreDefaults(.devices, preferences: preferences)
            _ = try await editor.commit(to: session, save: false)
            let kept = try await session.setting("sf2_file")
            report["restoreDefaultsKeeps"] = kept == font.path(percentEncoded: false)
            if kept != font.path(percentEncoded: false) { fail("Restore Defaults in Devices changed sf2_file to \(kept ?? "nil")") }

            // MIDI Panic.
            try await send([0x90, 69, 0x64])
            _ = await listen("before panic")
            try await session.midiPanic()
            let panicked = await listen("after panic")
            report["afterPanic"] = panicked
            if (panicked["activeVoices"] as? Int ?? 1) != 0 { fail("MIDI Panic left \(panicked) sounding") }

            // Remove: no SoundFont, MIDI silent.
            try await send([0x90, 69, 0x64])
            let removedStatus = try await session.setSoundFont(nil)
            store.remove()
            let removed = await listen("removed")
            report["removed"] = removed.merging(["state": "\(removedStatus.soundFont)", "storePath": store.path,
                                                 "sf2_file": (try? await session.setting("sf2_file")) ?? "nil"]) { a, _ in a }
            if removedStatus.soundFont != .none || (removed["activeVoices"] as? Int ?? 1) != 0 || store.path != "" {
                fail("after Remove: \(removedStatus.soundFont), \(removed), store \(store.path)")
            }
            if turnedOn {
                try await session.setSetting("USEMPU98", to: "false")
                try await session.reset()
            }
        } catch {
            fail("\(error)")
        }
        return report
    }

    /// The app's model, for the menu check (the menus are built from it).
    static var appModel: AppModel?

    /// The app icons: the bundle declares Neko98-Ra43 as its icon, the asset
    /// catalog holds the three Icon Composer icons, and each icon's light and
    /// dark artwork loads, covers the icon's shape and differs from the other.
    /// Then the Dock tile (DockIcon): each alternate shows the artwork for
    /// the icon style and the app's appearance (IconStyle.usesDarkArtwork:
    /// the default style stays light in the dark interface, a dark style is
    /// dark, an automatic one follows the interface) and follows a change of
    /// either (the style given to DockIcon here, NSApp.appearance set for
    /// the app only), and the reset goes back to the bundle's icon. The
    /// machine types' icons follow MachineIcon's rule. The report holds the
    /// icon style as NP2A reads it (the sandboxed app reads the global
    /// preference). The self-test has no Dock tile (its activation policy
    /// is prohibited), so nothing shows. Writes the artwork (256 px) and the
    /// system's rendering of the app's icon (512 and 32 px) as PNGs into the
    /// output directory.
    private static func appIconCheck(output: URL, failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        func fail(_ message: String) {
            failures.append("appIcon: \(message)")
        }
        func writePNG(_ bitmap: NSBitmapImageRep, _ name: String) -> String? {
            let url = output.appending(path: name)
            guard let png = bitmap.representation(using: .png, properties: [:]), (try? png.write(to: url)) != nil else {
                fail("\(name) not written")
                return nil
            }
            return url.path
        }
        let info = Bundle.main.infoDictionary ?? [:]
        let iconName = info["CFBundleIconName"] as? String
        report["CFBundleIconName"] = iconName ?? "missing"
        report["CFBundleIconFile"] = info["CFBundleIconFile"] as? String ?? "missing"
        if iconName != AppIcon.bundleIcon.rawValue {
            fail("CFBundleIconName is \(iconName ?? "missing"), not \(AppIcon.bundleIcon.rawValue)")
        }

        var icons: [String: Any] = [:]
        for icon in AppIcon.allCases {
            var entry: [String: Any] = [:]
            if let compiled = icon.compiledImage {
                entry["compiledSizes"] = compiled.representations.map(\.pixelsWide)
            } else {
                fail("\(icon.rawValue) is not in the asset catalog")
            }
            var bitmaps: [NSBitmapImageRep] = []
            for dark in [false, true] {
                let variant = dark ? "dark" : "light"
                guard let image = icon.image(dark: dark) else {
                    fail("\(icon.rawValue) \(variant): no image")
                    continue
                }
                let bitmap = iconBitmap(image, pixels: 256)
                let coverage = (iconCoverage(bitmap) * 1000).rounded() / 1000
                var variantReport: [String: Any] = [
                    "sizes": image.representations.map(\.pixelsWide), "coverage": coverage,
                ]
                // The icon's rounded square alone covers some 60 % of the canvas.
                if coverage < 0.5 {
                    fail("\(icon.rawValue) \(variant): only \(coverage) of the canvas is drawn")
                }
                variantReport["png"] = writePNG(bitmap, "icon-\(icon.rawValue)-\(variant).png")
                entry[variant] = variantReport
                bitmaps.append(bitmap)
            }
            if bitmaps.count == 2, sameBitmaps(bitmaps[0], bitmaps[1]) {
                fail("\(icon.rawValue): the light and the dark image are the same")
            }
            icons[icon.rawValue] = entry
        }
        report["icons"] = icons

        // The system's rendering of the app's icon: not the generic one.
        let systemIcon = NSWorkspace.shared.icon(forFile: Bundle.main.bundlePath)
        report["systemIcon"] = [512, 32].compactMap { pixels in
            writePNG(iconBitmap(systemIcon, pixels: pixels), "bundle-icon-\(pixels).png")
        }
        // How much of the canvas the icon's body takes (the bounding box of
        // its pixels at least half opaque), the system's rendering of the
        // bundle's icon and each Dock artwork alike: the GUI pass saw the
        // RA2 and DA/U2 tiles a little smaller than the bundle's in the
        // Dock. Reported, not checked: a difference here would be in the
        // artwork; none means the Dock draws an application icon image a
        // little smaller than the bundle's icon.
        var bodies: [String: Double] = ["bundle (system rendering)": iconBodyFraction(iconBitmap(systemIcon, pixels: 256))]
        for icon in AppIcon.allCases {
            if let image = icon.image(dark: false) {
                bodies[icon.rawValue] = iconBodyFraction(iconBitmap(image, pixels: 256))
            }
        }
        report["bodyFraction (not checked)"] = bodies
        if sameBitmaps(iconBitmap(systemIcon, pixels: 64),
                       iconBitmap(NSWorkspace.shared.icon(for: .applicationBundle), pixels: 64)) {
            fail("the system shows the generic application icon for the app")
        }

        // The machine types' icons.
        let rule: [(CoreKind, [String: String], AppIcon)] = [
            (.pc9821, [:], .ra43), (.pc9821, ["USE144FD": "true"], .ra43),
            (.pc9801, [:], .ra2), (.pc9801, ["USE144FD": "false"], .ra2), (.pc9801, ["USE144FD": "true"], .dau2),
        ]
        for (kind, settings, expected) in rule where MachineIcon.icon(for: kind, settingsAtReset: settings) != expected {
            fail("\(kind.rawValue) with \(settings) does not show \(expected.rawValue)")
        }

        // The Dock tile.
        let dock = DockIcon.shared
        let readStyle = dock.readIconStyle
        report["iconStyle"] = readStyle() ?? "(not set: the default style)"
        func tile() -> NSBitmapImageRep {
            iconBitmap(NSApp.applicationIconImage, pixels: 256)
        }
        let originalAppearance = NSApp.appearance
        // Capture both system-rendered snapshots under one drawing appearance.
        // The current drawing appearance can change across an await, even
        // after restoring NSApp.appearance. Do not retain AppKit's live image.
        let bundleAppearance = NSApp.effectiveAppearance
        func bundleSnapshot() -> NSBitmapImageRep {
            var snapshot: NSBitmapImageRep!
            bundleAppearance.performAsCurrentDrawingAppearance { snapshot = tile() }
            return snapshot
        }
        let bundleTile = bundleSnapshot()
        var dockReport: [String: Any] = [:]
        // (icon style, interface, dark artwork expected)
        let cases: [(String?, NSAppearance.Name, Bool)] = [
            (nil, .aqua, false), (nil, .darkAqua, false), ("RegularDark", .aqua, true), ("RegularLight", .darkAqua, false),
            ("RegularAutomatic", .aqua, false), ("RegularAutomatic", .darkAqua, true), ("ClearDark", .aqua, true),
            ("TintedAutomatic", .darkAqua, true), ("TintedLight", .darkAqua, false),
        ]
        for icon in AppIcon.allCases where icon != AppIcon.bundleIcon {
            var seen: [String: Any] = [:]
            for (index, (style, name, dark)) in cases.enumerated() {
                dock.readIconStyle = { style }
                NSApp.appearance = NSAppearance(named: name)
                if index == 0 {
                    dock.show(icon)
                } else {
                    dock.refresh()
                }
                // AppKit keeps its own 512-point copy of the image, so the
                // tile need not match the artwork's pixels exactly: it must be
                // close to the expected artwork and closer to it than to the
                // other one.
                let expected = icon.image(dark: dark).map { iconBitmap($0, pixels: 256) }
                let other = icon.image(dark: !dark).map { iconBitmap($0, pixels: 256) }
                var shown = false
                var difference: Double?
                var otherDifference: Double?
                for _ in 0..<20 {
                    if dock.icon == icon, dock.showsDarkArtwork == dark, let expected, let other {
                        let shownTile = tile()
                        let near = meanDifference(shownTile, expected)
                        let far = meanDifference(shownTile, other)
                        difference = (near * 100).rounded() / 100
                        otherDifference = (far * 100).rounded() / 100
                        shown = near < 4 && near < far
                    }
                    if shown { break }
                    try? await Task.sleep(for: .milliseconds(50))
                }
                let label = "\(style ?? "default") in \(name == .darkAqua ? "dark" : "light")"
                seen[label] = [
                    "artwork": dark ? "dark" : "light", "shown": shown, "meanDifference": difference ?? -1,
                    "meanDifferenceFromTheOther": otherDifference ?? -1,
                ]
                if !shown {
                    fail("Dock tile: \(icon.rawValue), icon style \(label), does not show its \(dark ? "dark" : "light") image")
                }
            }
            dockReport[icon.rawValue] = seen
        }
        dock.readIconStyle = readStyle
        // Clear the custom image under the same appearance as the reference.
        // Let AppKit finish restoring the system-rendered image just as we
        // wait for the selected artwork above. Keep the exact pixel check.
        NSApp.appearance = originalAppearance
        dock.reset()
        var reset = false
        for attempt in 1...20 {
            let restored = bundleSnapshot()
            reset = dock.icon == AppIcon.bundleIcon && dock.showsDarkArtwork == nil && sameBitmaps(restored, bundleTile)
            if reset || attempt == 20 {
                dockReport["resetChecks"] = attempt
                if !reset {
                    let difference = meanDifference(restored, bundleTile)
                    dockReport["resetDetails"] = [
                        "icon": dock.icon.rawValue, "appearance": bundleAppearance.name.rawValue,
                        "restoredAppearance": NSApp.effectiveAppearance.name.rawValue,
                        "meanDifference": difference.isFinite ? difference : -1,
                    ] as [String: Any]
                    dockReport["before"] = writePNG(bundleTile, "dock-before.png")
                    dockReport["after"] = writePNG(restored, "dock-after.png")
                }
                break
            }
            try? await Task.sleep(for: .milliseconds(50))
        }
        dockReport["reset"] = reset
        if !reset {
            fail("Dock tile: the reset does not show the bundle's icon")
        }
        report["dockTile"] = dockReport
        return report
    }

    /// `image` drawn into a square bitmap of `pixels` pixels.
    private static func iconBitmap(_ image: NSImage, pixels: Int) -> NSBitmapImageRep {
        let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels,
                                      bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                      colorSpaceName: .deviceRGB, bytesPerRow: pixels * 4, bitsPerPixel: 32)!
        bitmap.size = NSSize(width: pixels, height: pixels)
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        // Include transparent pixels in the snapshot independently of the backing store.
        image.draw(in: NSRect(x: 0, y: 0, width: pixels, height: pixels), from: .zero, operation: .copy, fraction: 1)
        NSGraphicsContext.restoreGraphicsState()
        return bitmap
    }

    /// The side of the bounding box of the bitmap's pixels that are at least
    /// half opaque, as a share of the bitmap's side (the larger of width and
    /// height), to three places.
    private static func iconBodyFraction(_ bitmap: NSBitmapImageRep) -> Double {
        guard let data = bitmap.bitmapData else { return 0 }
        var (minX, minY, maxX, maxY) = (Int.max, Int.max, -1, -1)
        for y in 0..<bitmap.pixelsHigh {
            for x in 0..<bitmap.pixelsWide where data[y * bitmap.bytesPerRow + x * 4 + 3] >= 128 {
                minX = min(minX, x)
                maxX = max(maxX, x)
                minY = min(minY, y)
                maxY = max(maxY, y)
            }
        }
        guard maxX >= 0 else { return 0 }
        let side = Double(max(maxX - minX + 1, maxY - minY + 1)) / Double(bitmap.pixelsWide)
        return (side * 1000).rounded() / 1000
    }

    /// The share of the bitmap's pixels that are not transparent.
    private static func iconCoverage(_ bitmap: NSBitmapImageRep) -> Double {
        guard let data = bitmap.bitmapData else { return 0 }
        let count = bitmap.pixelsWide * bitmap.pixelsHigh
        var drawn = 0
        for pixel in 0..<count where data[pixel * 4 + 3] != 0 {
            drawn += 1
        }
        return Double(drawn) / Double(count)
    }

    /// The mean difference of two bitmaps' channels (0-255); infinity when
    /// their sizes differ.
    private static func meanDifference(_ a: NSBitmapImageRep, _ b: NSBitmapImageRep) -> Double {
        guard a.pixelsWide == b.pixelsWide, a.pixelsHigh == b.pixelsHigh, a.bytesPerRow == b.bytesPerRow,
              let da = a.bitmapData, let db = b.bitmapData else { return .infinity }
        let count = a.bytesPerRow * a.pixelsHigh
        var sum = 0
        for index in 0..<count {
            sum += abs(Int(da[index]) - Int(db[index]))
        }
        return Double(sum) / Double(count)
    }

    private static func sameBitmaps(_ a: NSBitmapImageRep, _ b: NSBitmapImageRep) -> Bool {
        guard a.pixelsWide == b.pixelsWide, a.pixelsHigh == b.pixelsHigh, a.bytesPerRow == b.bytesPerRow,
              let da = a.bitmapData, let db = b.bitmapData else { return false }
        return memcmp(da, db, a.bytesPerRow * a.pixelsHigh) == 0
    }

    /// Lays out the main window's content (ScreenWithStatusBar with the
    /// screen view and a status bar, as in the window) in a window with a
    /// toolbar that is never shown, sizes it with WindowSizing as View >
    /// Actual Size and Double Size do, and checks that the Metal view is
    /// exactly the picture at that scale: at 1x and 2x with the status bar,
    /// at 1x without it, and after hiding and showing the bar again at 1x
    /// (the picture keeps its size). Also reports the view that a click on the bar would hit.
    private static func statusBarCheck(session: EmulatorSession, failures: inout [String]) async -> [String: Any] {
        let picture = ScreenGeometry.displaySize(session.screenSize, aspect: .squarePixels)
        var report: [String: Any] = [
            "height": StatusBarMetrics.height,
            "pictureSize": [picture.width, picture.height],
        ]
        guard let renderer = try? MetalScreenRenderer(frameStore: session.frameStore) else {
            failures.append("status bar check: no Metal renderer")
            return report
        }
        // What the screen view sends to the keyboard (Caps Lock when it
        // takes focus) goes nowhere.
        let input = InputController(keyboard: KeyboardController(mapping: KeyMapping(layout: .jis)) { _, _ in })
        let sampler = StatusBarSampler()
        func content(statusBar: Bool) -> ScreenWithStatusBar<ScreenArea, StatusBarContent> {
            ScreenWithStatusBar(showsStatusBar: statusBar) {
                ScreenArea(renderer: renderer, input: input, startupError: nil)
            } statusBar: {
                StatusBarContent(message: nil,
                                 floppies: [FloppyStatus(drive: 0, name: nil), FloppyStatus(drive: 1, name: nil)],
                                 cd: nil, audio: AudioStatus(sampleRate: 44_100, isMuted: true, isUnavailable: false),
                                 isRunning: false, mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                 sampler: sampler)
            }
        }
        let hosting = NSHostingView(rootView: content(statusBar: true))
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 960, height: 640),
                              styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                              backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        window.isRestorable = false
        window.toolbar = NSToolbar(identifier: "NP2ASelfTest")
        window.toolbarStyle = .unified
        window.contentView = hosting
        defer {
            window.contentView = nil
            window.close()
        }
        report["toolbarHeight"] = WindowSizing.toolbarHeight(window)

        var checks: [[String: Any]] = []
        func check(_ name: String, statusBar: Bool, factor: Double, expected: CGSize) async -> CGSize? {
            let size = await metalViewSize(in: hosting)
            let content = window.contentRect(forFrameRect: window.frame).size
            checks.append([
                "name": name, "statusBar": statusBar, "zoom": factor,
                "windowContent": [content.width, content.height],
                "metalView": size.map { [$0.width, $0.height] } ?? [],
                "expected": [expected.width, expected.height],
            ])
            if size != expected {
                failures.append("status bar check \(name): Metal view \(size.map { "\($0.width) x \($0.height)" } ?? "missing"), "
                                + "expected \(expected.width) x \(expected.height)")
            }
            return size
        }
        for (factor, statusBar) in [(1.0, true), (2.0, true), (1.0, false)] {
            hosting.rootView = content(statusBar: statusBar)
            WindowSizing.zoom(window, picture: picture, chrome: WindowSizing.chrome(window, statusBar: statusBar),
                              factor: factor, animate: false)
            let expected = CGSize(width: picture.width * factor, height: picture.height * factor)
            _ = await check("\(Int(factor))x \(statusBar ? "with" : "without") the bar", statusBar: statusBar,
                            factor: factor, expected: expected)
        }
        // The first launch's place: the middle of the screen.
        WindowSizing.centre(window)
        if let visible = window.screen?.visibleFrame ?? NSScreen.main?.visibleFrame {
            let frame = window.frame
            report["firstLaunchCentred"] = abs(frame.midX - visible.midX) <= 1 && abs(frame.midY - visible.midY) <= 1
            if abs(frame.midX - visible.midX) > 1 || (frame.height <= visible.height && abs(frame.midY - visible.midY) > 1) {
                failures.append("status bar check: the first window is not centred (\(frame) in \(visible))")
            }
        }
        // View > Hide Status Bar at 1x: the window shrinks by the bar.
        hosting.rootView = content(statusBar: true)
        WindowSizing.zoom(window, picture: picture, chrome: WindowSizing.chrome(window, statusBar: true),
                          factor: 1, animate: false)
        _ = await metalViewSize(in: hosting)
        hosting.rootView = content(statusBar: false)
        WindowSizing.statusBarChanged(window, shown: false, picture: picture)
        _ = await check("1x after hiding the bar", statusBar: false, factor: 1, expected: picture)
        // View > Show Status Bar: the window grows by the bar.
        hosting.rootView = content(statusBar: true)
        WindowSizing.statusBarChanged(window, shown: true, picture: picture)
        _ = await check("1x after showing the bar", statusBar: true, factor: 1, expected: picture)
        report["checks"] = checks

        // A click on the middle of the bar: the view it hits must not take
        // keyboard focus from the screen.
        let barPoint = NSPoint(x: window.contentRect(forFrameRect: window.frame).width / 2, y: StatusBarMetrics.height / 2)
        let hit = hosting.hitTest(hosting.superview?.convert(barPoint, from: nil) ?? barPoint)
        report["barHit"] = [
            "view": hit.map { String(describing: type(of: $0)) } ?? "none",
            "isMetalView": hit is MTKView,
            "acceptsFirstResponder": hit?.acceptsFirstResponder ?? false,
        ]
        if hit is MTKView {
            failures.append("status bar check: a click on the bar reaches the screen view")
        }
        report["shown"] = true
        return report
    }

    /// The status bar's message in the room the items leave
    /// (StatusMessageSlot), in bars as wide as the window at several sizes:
    /// a notice whose detail does not fit whole shows as much of it as fits,
    /// cut short at the end and filling the room, not the title alone (GUI
    /// pass 4: a resume notice showed only its title in a bar with room to
    /// spare); one that fits shows whole. Also the notice's lines joined
    /// into one (Notice.singleLine: no space after a full-width 。).
    private static func statusMessageCheck(failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = [:]
        let japanese = Notice.singleLine("「a.hdi」が変わりました。\n\nディスクを守るため。")
        let english = Notice.singleLine("A changed.\n\nTo protect\nthe disks")
        report["singleLine"] = [japanese, english]
        if japanese != "「a.hdi」が変わりました。ディスクを守るため。" || english != "A changed. To protect the disks" {
            failures.append("status bar message: lines joined as \(japanese) / \(english)")
        }

        let probe = StatusMessageProbe()
        let sampler = StatusBarSampler()
        func bar(_ message: StatusMessage) -> some View {
            StatusBarContent(message: message,
                             floppies: [FloppyStatus(drive: 0, name: "Disk.hdm"), FloppyStatus(drive: 1, name: nil)],
                             cd: CDStatus(name: nil), hardDisks: ["IDE #0: a.hdi"],
                             audio: AudioStatus(sampleRate: 44_100, isMuted: false, isUnavailable: false),
                             isRunning: true, mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                             sampler: sampler)
                .frame(height: StatusBarMetrics.height)
                .environment(\.statusMessageProbe, probe)
        }
        // A sample longer than any bar (the alert's text), and the lines the
        // bar shows after a resume refused because an image changed or is
        // gone.
        let line = "“hd10-moved.nhd” (IDE #0) changed after NP2A saved the machine’s state."
        let long = StatusMessage(id: "long", symbol: "exclamationmark.triangle",
                                 title: String(localized: "Could Not Resume"),
                                 detail: Notice.singleLine(AppModel.imagesChangedMessage([line])),
                                 isProminent: true, isWarning: true)
        let refused = StatusMessage(id: "refused", symbol: "exclamationmark.triangle",
                                    title: String(localized: "Could Not Resume"),
                                    detail: AppModel.imagesChangedStatusLine, isProminent: true, isWarning: true)
        let missing = StatusMessage(id: "missing", symbol: "exclamationmark.triangle",
                                    title: String(localized: "Could Not Resume"),
                                    detail: AppModel.imageMissingStatusLine, isProminent: true, isWarning: true)
        let short = StatusMessage(id: "short", symbol: "checkmark.circle", title: "State Saved",
                                  detail: "Saved to slot 1.", isProminent: true)
        var cases: [[String: Any]] = []
        for (name, message, width) in [("long, 1280 pt", long, 1280.0), ("long, 960 pt", long, 960.0),
                                       ("long, 640 pt", long, 640.0), ("short, 960 pt", short, 960.0),
                                       ("resume refused, 960 pt", refused, 960.0),
                                       ("resume refused, image missing, 960 pt", missing, 960.0)] {
            probe.clear()
            let hosting = NSHostingView(rootView: bar(message))
            let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: width, height: StatusBarMetrics.height),
                                  styleMask: [.borderless], backing: .buffered, defer: true)
            window.isReleasedWhenClosed = false
            window.isRestorable = false
            window.contentView = hosting
            var last: [StatusMessageProbe.Part: CGFloat] = [:]
            for step in 0..<50 {
                hosting.layoutSubtreeIfNeeded()
                window.layoutIfNeeded()
                try? await Task.sleep(for: .milliseconds(20))
                if step >= 5, probe.widths == last, probe.widths[.slot] != nil { break }
                last = probe.widths
            }
            window.contentView = nil
            window.close()
            let widths = probe.widths
            let slot = widths[.slot] ?? 0, label = widths[.label] ?? 0
            let title = widths[.title] ?? 0, detail = widths[.detail]
            cases.append(["case": name, "form": probe.form?.rawValue ?? "none", "slot": slot, "label": label,
                          "title": title, "detail": detail ?? 0])
            guard widths[.slot] != nil, widths[.label] != nil else {
                failures.append("status bar message \(name): nothing measured (\(widths))")
                continue
            }
            // The title, the symbol and the gaps, then at least the least
            // of the detail worth showing: the detail must be there.
            let roomForDetail = slot - title - 30 >= StatusMessageLabel.minimumDetailWidth
            if roomForDetail, detail == nil {
                failures.append("status bar message \(name): the detail is left out in a \(Int(slot)) pt room "
                                + "(title \(Int(title)) pt, form \(probe.form?.rawValue ?? "none"))")
            }
            if probe.form == .cutDetail, label < slot - 1 {
                failures.append("status bar message \(name): the cut detail leaves room unused "
                                + "(label \(Int(label)) of \(Int(slot)) pt)")
            }
            if label > slot + 1 {
                failures.append("status bar message \(name): the label (\(Int(label)) pt) is wider than its room (\(Int(slot)) pt)")
            }
            if message.id == "short", probe.form != .full {
                failures.append("status bar message \(name): a message that fits shows as \(probe.form?.rawValue ?? "none")")
            }
        }
        report["cases"] = cases
        return report
    }

    /// Size of the Metal view in points, once the layout has settled (nil if
    /// there is none). Stops the view's own drawing.
    private static func metalViewSize(in root: NSView) async -> CGSize? {
        var last: CGSize?
        for _ in 0..<50 {
            root.layoutSubtreeIfNeeded()
            if let view = metalView(in: root) {
                view.isPaused = true
                let size = view.convert(view.bounds, to: nil).size
                if size == last, size.width > 0 { return size }
                last = size
            }
            try? await Task.sleep(for: .milliseconds(20))
        }
        return last
    }

    private static func metalView(in view: NSView) -> MTKView? {
        if let metal = view as? MTKView { return metal }
        for subview in view.subviews {
            if let metal = metalView(in: subview) { return metal }
        }
        return nil
    }

    /// The sample rates the audio path runs at: the core's, the audio
    /// output's and the queue level the pacer aims for.
    private static func audioRates(_ session: EmulatorSession) async -> [String: Any] {
        var rates: [String: Any] = [
            "coreSampleRate": (try? await session.perform { $0.audioSampleRate }) ?? 0,
            "pacerTargetFrames": session.audioTargetFrames,
        ]
        if let output = session.audio {
            rates["outputSampleRate"] = output.sampleRate
            rates["outputTargetFrames"] = output.targetQueuedFrames
        }
        return rates
    }

    /// Checks that the audio output runs at the core's rate and the pacer
    /// aims for its queue level; adds a failure (named after when) if not.
    private static func checkRates(_ rates: [String: Any], when: String, failures: inout [String]) {
        let core = rates["coreSampleRate"] as? Int ?? 0
        let pacer = rates["pacerTargetFrames"] as? Int ?? 0
        if let output = rates["outputSampleRate"] as? Int {
            if output != core {
                failures.append("\(when): audio output at \(output) Hz, core at \(core) Hz")
            }
            if let target = rates["outputTargetFrames"] as? Int, pacer != target {
                failures.append("\(when): pacer aims for \(pacer) frames, the audio output for \(target)")
            }
        } else if pacer != 0 {
            failures.append("\(when): pacer aims for \(pacer) frames without an audio output")
        }
    }

    /// Changes the sample rate as the Settings window does (the changed
    /// machine settings written to the core, not saved), then resets as its
    /// Reset Now button does, and reports the rates before and after.
    private static func switchSampleRate(_ session: EmulatorSession, to rate: UInt32, atFrame frame: UInt64,
                                         failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = ["requestedSampleRate": rate, "frame": frame]
        let output = session.audio
        let before = await audioRates(session)
        report["before"] = before
        checkRates(before, when: "before the rate switch", failures: &failures)
        if let output {
            let stats = output.statistics
            report["statisticsBefore"] = ["renderedFrames": stats.renderedFrames, "pulledFrames": stats.pulledFrames,
                                          "droppedFrames": stats.droppedFrames, "underruns": stats.underruns,
                                          "underrunFrames": stats.underrunFrames]
        }
        do {
            let values = try await session.settings(CoreCatalog(session.kind).machineSettingsKeys)
            let applied = MachineSettings(values: values, kind: session.kind)
            var edited = applied
            edited.sampleRate = rate
            let changes = edited.changes(from: applied)
            report["settingChanges"] = changes.map { "\($0.key)=\($0.value)" }
            for change in changes {
                try await session.setSetting(change.key, to: change.value)
            }
            try await session.reset()
        } catch {
            failures.append("rate switch: \(error)")
            return report
        }
        let after = await audioRates(session)
        report["after"] = after
        report["outputReplaced"] = output != nil && session.audio !== output
        checkRates(after, when: "after the rate switch", failures: &failures)
        if after["coreSampleRate"] as? Int != Int(rate) {
            failures.append("after the rate switch: core at \(after["coreSampleRate"] ?? 0) Hz, not \(rate) Hz")
        }
        return report
    }

    /// On a fresh base directory (no np2a.ini) and fresh preferences, every
    /// pane matches the app profile and preferences it will restore.
    private static func settingsDefaultsCheck(_ session: EmulatorSession, options: Options,
                                              failures: inout [String]) async -> [String: Any] {
        if options.baseDirectory != nil {
            return ["skipped": "--base-dir: the settings are that folder's np2a.ini"]
        }
        let catalog = CoreCatalog(session.kind)
        let defaults = options.coreBench ? catalog.defaults : catalog.appDefaults
        if options.sampleRate != defaults.sampleRate {
            return ["skipped": "--sample-rate \(options.sampleRate) is not the default"]
        }
        let kind = session.kind
        let editor = MachineSettingsEditor(kind: kind)
        await editor.load(session)
        guard editor.isLoaded else {
            failures.append("settingsDefaults: the settings could not be read")
            return [:]
        }
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        var panes: [String: Any] = [:]
        for pane in SettingsPane.allCases {
            let differing = editor.settings.keysDifferingFromDefaults(pane.restoredKeys(in: kind), using: defaults)
            if options.coreBench ? differing.isEmpty : pane.isAtDefaults(editor.settings, preferences) {
                panes[pane.rawValue] = "at defaults"
            } else {
                panes[pane.rawValue] = differing
                failures.append("settingsDefaults: \(pane.rawValue) is not at its defaults (\(differing.joined(separator: ", ")))")
            }
        }
        // The CPU type the Machine pane shows (matched from the editor's
        // values): a preset, not Custom, and the one the core matches.
        // (The PC-9801 machine has no CPU type presets: its CPU is the
        // 80286 or the V30.)
        guard !EmulatorCore.cpuPresets(kind: kind).isEmpty else {
            return ["panes": panes, "cpuType": CoreCatalog.selectsV30(dipSwitches: editor.settings[bytes: "DIPswtch"]) ? "V30" : "80286"]
        }
        var cpuType = "custom"
        if let index = EmulatorCore.cpuPreset(matching: editor.settings.values, kind: kind) {
            cpuType = EmulatorCore.cpuPresets(kind: kind)[index]
        } else {
            failures.append("settingsDefaults: the default CPUID settings match no CPU type preset")
        }
        do {
            let core = try await session.currentCPUPreset()
            if core != EmulatorCore.cpuPreset(matching: editor.settings.values, kind: kind) {
                failures.append("settingsDefaults: the core matches CPU type \(String(describing: core)), the pane another")
            }
        } catch {
            failures.append("settingsDefaults: the CPU type could not be read (\(error))")
        }
        return ["panes": panes, "cpuType": cpuType]
    }

    /// Restore Defaults of every pane as the Settings window runs it
    /// (MachineSettingsEditor and SettingsPane, preferences in memory): from
    /// the defaults, a setting that applies at once and one that applies at
    /// a reset are changed where the pane has them, and its preferences;
    /// only the second makes a reset pending, and only it makes the window
    /// ask before restoring. Then the pane's settings and preferences must
    /// be the defaults, the hard disk images must stay, and (unless the base
    /// directory was given, whose np2a.ini is not saved) np2a.ini must hold
    /// the defaults.
    private static func settingsRestoreCheck(_ session: EmulatorSession, base: URL, save: Bool,
                                             failures: inout [String]) async -> [String: Any] {
        var report: [String: Any] = ["saved": save]
        let kind = session.kind
        let catalog = CoreCatalog(kind)
        let editor = MachineSettingsEditor(kind: kind)
        await editor.load(session)
        guard editor.isLoaded else {
            failures.append("settingsRestore: the settings could not be read")
            return report
        }
        let preferences = AppPreferences(store: MemoryPreferenceStore())
        var images: [String: String] = [:]
        for slot in catalog.hardDiskSlots {
            images["\(slot)"] = try? await session.hardDiskPath(slot)
        }
        var panes: [String: Any] = [:]
        do {
            for pane in SettingsPane.allCases {
                var result: [String: Any] = [:]
                func fail(_ message: String) {
                    failures.append("settingsRestore \(pane.rawValue): \(message)")
                }
                pane.restoreDefaults(&editor.settings, preferences)
                _ = try await editor.commit(to: session, save: false)

                var resetPending = false
                func changeSetting(_ key: String) async throws -> Bool {
                    var values = editor.settings.values
                    guard let value = otherValue(key, than: values[key], kind: kind) else {
                        fail("no test value for \(key)")
                        return false
                    }
                    values[key] = value
                    editor.settings = MachineSettings(values: values, kind: kind)
                    let written = try await editor.commit(to: session, save: false)
                    if written != [key] { fail("changing \(key) wrote \(written)") }
                    return written.contains(where: MachineSettings.takesEffectAtReset)
                }
                let restorable = pane.restoredKeys(in: kind)
                if let key = restorable.first(where: { !MachineSettings.takesEffectAtReset($0) }) {
                    resetPending = try await changeSetting(key)
                    result["live"] = key
                    if resetPending { fail("\(key) made a reset pending") }
                    if pane.restoreTakesEffectAtReset(editor.settings) { fail("restoring \(key) would ask first") }
                }
                if let key = restorable.first(where: MachineSettings.takesEffectAtReset) {
                    resetPending = try await changeSetting(key) || resetPending
                    result["reset"] = key
                    if !resetPending { fail("\(key) did not make a reset pending") }
                    if !pane.restoreTakesEffectAtReset(editor.settings) { fail("restoring \(key) would not ask first") }
                }
                for key in pane.preferenceKeys {
                    Self.change(key, in: preferences)
                }
                if pane.isAtDefaults(editor.settings, preferences) { fail("still at defaults after the changes") }

                // Exercise each of the two targets of the footer menu
                // before testing the entire pane against the running core.
                if !pane.preferenceKeys.isEmpty {
                    var copy = editor.settings
                    let shared = preferences.values
                    pane.restoreDefaults(&copy, preferences, scope: .machine)
                    if preferences.values != shared || !pane.isAtDefaults(copy, preferences, scope: .machine) {
                        fail("restoring the machine did not isolate its settings")
                    }
                    copy = editor.settings
                    pane.restoreDefaults(&copy, preferences, scope: .shared)
                    if copy != editor.settings || !pane.isAtDefaults(copy, preferences, scope: .shared)
                        || pane.restoreTakesEffectAtReset(copy, scope: .shared) {
                        fail("restoring shared preferences affected the machine")
                    }
                    for key in pane.preferenceKeys { Self.change(key, in: preferences) }
                }
                editor.restoreDefaults(pane, preferences: preferences)
                let written = try await editor.commit(to: session, save: save)
                result["restored"] = written
                result["resetPending"] = resetPending || written.contains(where: MachineSettings.takesEffectAtReset)
                let core = MachineSettings(values: try await session.settings(catalog.machineSettingsKeys), kind: kind)
                let differing = core.keysDifferingFromDefaults(restorable, using: catalog.appDefaults)
                if !differing.isEmpty { fail("not the defaults in the core: \(differing)") }
                if !preferences.isAtDefaults(pane.preferenceKeys) { fail("preferences not at their defaults") }
                if !pane.isAtDefaults(editor.settings, preferences) { fail("the pane is not at its defaults") }
                panes[pane.rawValue] = result
            }
        } catch {
            failures.append("settingsRestore: \(error)")
        }
        report["panes"] = panes
        for slot in catalog.hardDiskSlots {
            let path = try? await session.hardDiskPath(slot)
            if path != images["\(slot)"] {
                failures.append("settingsRestore: the image of \(slot) changed")
            }
        }
        report["images"] = images

        // np2a.ini, as saved by the last commit.
        guard save else { return report }
        let ini = base.appending(path: "np2a.ini")
        guard let text = try? String(contentsOf: ini, encoding: .utf8) else {
            failures.append("settingsRestore: \(ini.path) was not written")
            return report
        }
        var values: [String: String] = [:]
        var inSection = false
        for line in text.split(whereSeparator: \.isNewline) {
            let line = line.trimmingCharacters(in: .whitespaces)
            if line.hasPrefix("[") {
                inSection = line == "[\(kind.settingsSection)]"
            } else if inSection, let equals = line.firstIndex(of: "=") {
                values[String(line[..<equals])] = String(line[line.index(after: equals)...])
            }
        }
        let keys = SettingsPane.allCases.flatMap(\.coreKeys).filter(catalog.has)
        let missing = keys.filter { values[$0] == nil }
        let differing = MachineSettings(values: values, kind: kind).keysDifferingFromDefaults(keys, using: catalog.appDefaults)
        if !missing.isEmpty || !differing.isEmpty {
            failures.append("settingsRestore: np2a.ini lacks \(missing), holds other values for \(differing)")
        }
        report["iniChecked"] = keys.count
        return report
    }

    /// A value other than value (as MachineSettings formats it) for the keys
    /// settingsRestoreCheck changes.
    private static func otherValue(_ key: String, than value: String?, kind: CoreKind) -> String? {
        guard let value = value ?? EmulatorCore.settingDefault(key, kind: kind) else { return nil }
        return SettingValue.alternative(to: value, for: key, kind: kind)
    }

    /// Sets a preference to a value other than its default.
    private static func change(_ key: AppPreferences.Key, in p: AppPreferences) {
        let d = AppPreferences.defaults
        switch key {
        case .filter: p.filter = d.filter == .nearest ? .linear : .nearest
        case .aspect: p.aspect = d.aspect == .squarePixels ? .fourByThree : .squarePixels
        case .integerScalingInFullScreen: p.integerScalingInFullScreen = !d.integerScalingInFullScreen
        case .volume: p.volume = d.volume == 0.5 ? 0.25 : 0.5
        case .isMuted: p.isMuted = !d.isMuted
        case .pauseWhenInactive: p.pauseWhenInactive = !d.pauseWhenInactive
        case .pauseWhenMinimized: p.pauseWhenMinimized = !d.pauseWhenMinimized
        case .keyboardLayout: p.keyboardLayout = d.keyboardLayout == .iso ? .ansi : .iso
        case .conversionKeys: p.conversionKeys = d.conversionKeys == .none ? .commandKeys : .none
        case .mouseSpeed: p.mouseSpeed = d.mouseSpeed == 2 ? 3 : 2
        case .clickToCapture: p.clickToCapture = !d.clickToCapture
        case .seamlessMouse: p.seamlessMouse = !d.seamlessMouse
        case .gamepadMode: p.gamepadMode = d.gamepadMode == .keys ? .off : .keys
        case .remountFloppies: p.remountFloppies = !d.remountFloppies
        case .showsStatusBar: p.showsStatusBar = !d.showsStatusBar
        case .muteWhenInactive: p.muteWhenInactive = !d.muteWhenInactive
        case .confirmReset: p.confirmReset = !d.confirmReset
        case .f12Key: p.f12Key = d.f12Key == .copy ? .stop : .copy
        case .swapPageKeys: p.swapPageKeys = !d.swapPageKeys
        case .wheelAction: p.wheelAction = d.wheelAction == .volume ? .rollKeys : .volume
        case .modifiedWheelAction: p.modifiedWheelAction = d.modifiedWheelAction == .volume ? .rollKeys : .volume
        case .doNotSaveSettings: p.doNotSaveSettings = !d.doNotSaveSettings
        case .largeHardDisks: p.largeHardDisks = !d.largeHardDisks
        case .resume: p.resume = !d.resume
        case .gamepadButtons:
            var mapping = d.gamepadButtons
            mapping[.a] = mapping[.a].symmetricDifference(.rapidFire)
            p.gamepadButtons = mapping
        case .gamepadDPad: p.gamepadDPad = !d.gamepadDPad
        case .machineMode: p.machineMode = d.machineMode.other
        case .rsBackend: p.rsBackend = .portable
        }
    }

    private static func finish(report: [String: Any], failures: [String], options: Options) -> Int32 {
        var report = report
        report["result"] = failures.isEmpty ? "pass" : "fail"
        report["failures"] = failures
        do {
            let data = try JSONSerialization.data(withJSONObject: report, options: [.prettyPrinted, .sortedKeys])
            try data.write(to: options.output.appending(path: "report.json"))
            // The shell running a Developer ID build may not be allowed to
            // read its container. Return this run's report to the parent.
            if options.reportOnly || report["coreBenchProgress"] != nil ||
                ProcessInfo.processInfo.environment["NP2A_SELFTEST_REPORT_STDOUT"] == "1" {
                let json = try JSONSerialization.data(withJSONObject: report)
                FileHandle.standardOutput.write(Data("NP2A_SELFTEST_REPORT=".utf8) + json + Data([10]))
            }
        } catch {
            FileHandle.standardError.write(Data("selftest: report not written: \(error.localizedDescription)\n".utf8))
            return 2
        }
        return failures.isEmpty ? 0 : 1
    }

    /// (virtual key code, layout, expected PC-98 code)
    static let keyChecks: [(UInt16, KeyboardLayoutType, UInt8)] = [
        (0x00, .ansi, 0x1d),          // A
        (0x0c, .jis, 0x10),           // Q
        (0x24, .ansi, PC98Key.enter),
        (0x5d, .jis, PC98Key.yen),
        (0x5e, .jis, PC98Key.underscore),
        (0x32, .ansi, PC98Key.yen),   // ` on ANSI
        (0x66, .jis, PC98Key.nfer),   // 英数
        (0x68, .jis, PC98Key.xfer),   // かな
        (0x3a, .ansi, PC98Key.graph), // Option
        (0x7a, .ansi, PC98Key.f1),
        (0x67, .ansi, PC98Key.vf1),   // F11
        (0x71, .ansi, PC98Key.vf5),   // F15
        (0x52, .ansi, PC98Key.keypad0),
    ]

    private static func keyMappingCheck() async -> [String] {
        var failures: [String] = []
        for (keyCode, layout, expected) in keyChecks {
            let usage = MacVirtualKeyCodes.hidUsage(forKeyCode: keyCode, layout: layout)
            let code = usage.flatMap { KeyMapping(layout: layout).pc98Code(forHIDUsage: $0) }
            if code != expected {
                failures.append(String(format: "key 0x%02x (%@): got %@, expected 0x%02x", keyCode, layout.rawValue,
                                       code.map { String(format: "0x%02x", $0) } ?? "nil", expected))
            }
        }
        var released: [UInt8] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { code, down in
            if !down { released.append(code) }
        }
        keyboard.keyDown(hidUsage: 0x04)
        keyboard.keyDown(hidUsage: HIDUsage.leftShift)
        keyboard.releaseAll()
        if Set(released) != [0x1d, PC98Key.shift] {
            failures.append("release all keys: \(released)")
        }
        return failures
    }
}

/// The self-test's answers to the questions NP2A asks in alerts
/// (AppModel.answerQuestion): the answers queued, else Cancel (the last
/// button); each question's text and buttons and the window it would be a
/// sheet on are kept.
@MainActor
private final class QuestionAnswers {
    var answers: [NSApplication.ModalResponse] = []
    private(set) var asked: [[String: Any]] = []
    private(set) var windows: [NSWindow?] = []

    func answer(_ alert: NSAlert, _ window: NSWindow?) -> NSApplication.ModalResponse {
        asked.append(["title": alert.messageText, "message": alert.informativeText, "buttons": alert.buttons.map(\.title)])
        windows.append(window)
        guard answers.isEmpty else { return answers.removeFirst() }
        return NSApplication.ModalResponse(rawValue: NSApplication.ModalResponse.alertFirstButtonReturn.rawValue
                                           + max(alert.buttons.count - 1, 0))
    }
}
