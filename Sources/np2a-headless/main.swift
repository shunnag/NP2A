//
// np2a-headless: runs the emulator without a window, with optional disks,
// scripted input, audio recording and screenshots, and prints a summary.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Kit
#if NP2A_MIDI
import NeiroTestSupport
#endif

struct Options {
    /// nil: 600, or 300 a core with --switch-stress.
    var frames: Int?
    var core: CoreKind = .pc9821
    var switchStress: Int?
    var output: String?
    var baseDirectory: String?
    var romDirectory: String?
    var keepBaseDirectory = false
    var floppies: [String] = []
    var hardDisks: [String] = []
    var cd: String?
    var deterministic = false
    var model: MachineModel?
    var multiplier: UInt32?
    var printHash = false
    var keys = KeyScript(events: [])
    var mouse: MouseScript?
    var wav: String?
    var shotEvery = 0
    var shotDirectory: String?
    var realtime = false
    var printText = false
    var testFloppy: String?
    var toneHz: Int?
    var ssgToneHz: Int?
    var fmToneHz: Int?
    var midiNote = false
    var sampleRate: UInt32?
    var soundFont: String?
    var testSoundFont: String?
}

let usage = """
    usage: np2a-headless [options]

      --core pc9821|pc9801
                          the machine type: PC-9821 (IA-32 core, the default) or
                          PC-9801 (i286 core: no IDE, so --hdd fills the two SASI
                          units then SCSI IDs 0-3, and no --cd)
      --frames N          frames to run (default 600; one frame is about 1/56.4 s)
      --output PATH       PNG file for the last frame (default: np2a-headless.png)
      --base-dir DIR      directory with np2a.ini and optional ROM files
                          (default: a new empty temporary directory, removed at exit)
      --rom-dir DIR       directory with the ROM files (default: the base directory)
      --keep-base-dir     do not remove the temporary base directory
      --fdd PATH          insert a floppy image (repeat for drives 1, 2, 3, 4)
      --hdd PATH          attach a hard disk image (repeat: the IDE units set to
                          hard disk from the primary master on, then SCSI IDs
                          0-3; by default IDE 1, 3, 4 in np2a.ini numbering);
                          the machine is reset before the first frame
      --cd PATH           insert a CD-ROM image into the CD-ROM drive
      --keys SCRIPT       scripted key strokes: FRAME:KEY[+HOLD],... for example
                          600:RETURN,900:DOWN,905:z+40 (the key goes down when
                          FRAME frames have run and stays down HOLD frames,
                          default 6; KEY is a PC-98 key name or 0xNN)
      --mouse SCRIPT      scripted mouse: FRAME:DX/DY (move), FRAME:L[+HOLD] or
                          FRAME:R[+HOLD] (button), comma-separated
      --wav PATH          record all audio the core produced to a 16-bit WAV file
      --shot-every N      write a PNG every N frames (into --shot-dir)
      --shot-dir DIR      directory for --shot-every (default: shots)
      --realtime          pace to real time (default: run as fast as possible)
      --model vx|vm|epson machine model
      --multiplier N      CPU clock multiplier
      --deterministic     derive host time inputs from emulated time
      --sample-rate HZ    audio sample rate (22050, 44100, 48000, 88200 or 96000;
                          also 11025); default: np2a.ini's SampleHz, else 44100
      --hash              print hashes of the last frame and of the audio
      --print-text        print the text screen's non-empty rows (ASCII)
      --write-test-floppy PATH
                          write NP2A's generated boot test floppy (raw 2HD; use
                          the .hdm extension) and exit; it shows a message and
                          echoes typed characters on row 14
      --tone HZ           with --write-test-floppy: the floppy also starts the
                          beeper at about HZ Hz (at the default 2.4576 MHz clock)
      --ssg-tone HZ       with --write-test-floppy: the floppy also plays SSG
                          channel A at about HZ Hz (PC-9801-86 board)
      --fm-tone HZ        with --write-test-floppy: the floppy also plays a sine
                          on FM channel 1 at about HZ Hz (PC-9801-86 board)
      --midi-note         with --write-test-floppy: the floppy also puts the
                          MPU-PC98II at E0D0h into UART mode and sends a note-on
                          of note 69 (440 Hz with --write-test-soundfont's bank)
                          on channel 1; not with --ssg-tone or --fm-tone
      --soundfont PATH    the SoundFont for MIDI output (setting sf2_file); the
                          MIDI boards play only if enabled in np2a.ini
                          (USEMPU98, USE_SMPU)
      --write-test-soundfont PATH
                          write NeiroKit's generated test SoundFont (a sine; use
                          the .sf2 extension; not over an existing file) and
                          exit; builds with MIDI output only
      --switch-stress N   start the PC-9821 core, then the PC-9801 core, N times
                          in one process, each booting the generated test floppy
                          for --frames frames (default 300) and checking its
                          message, and report the process's memory footprint
                          at the start, after the first cycle and at the end;
                          with --soundfont, each core starts with the
                          MPU-PC98II on and the SoundFont chosen (an np2a.ini
                          of its own, in a directory it removes) and checks
                          that the SoundFont loaded and the synthesizer
                          exists. --base-dir is the base directory of every
                          start (np2a.ini is read, never written; with
                          --soundfont only its ROM files); other machine
                          options are ignored
      -h, --help          show this help

    The summary reports the audio peak and RMS level, overall and per 1000
    frames, so that "the machine made a sound" can be checked from the output.
    """

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data("np2a-headless: \(message)\n".utf8))
    exit(2)
}

func parseOptions() -> Options {
    var options = Options()
    var args = CommandLine.arguments.dropFirst()
    func value(_ name: String) -> String {
        guard let v = args.popFirst() else { fail("\(name) needs a value") }
        return v
    }
    while let arg = args.popFirst() {
        switch arg {
        case "--frames":
            guard let n = Int(value(arg)), n >= 0 else { fail("--frames needs a number") }
            options.frames = n
        case "--core":
            let name = value(arg).lowercased()
            guard let kind = CoreKind(rawValue: name) else { fail("--core needs pc9821 or pc9801") }
            options.core = kind
        case "--switch-stress":
            guard let n = Int(value(arg)), n > 0 else { fail("--switch-stress needs a positive number") }
            options.switchStress = n
        case "--output", "-o":
            options.output = value(arg)
        case "--base-dir":
            options.baseDirectory = value(arg)
        case "--rom-dir":
            options.romDirectory = value(arg)
        case "--keep-base-dir":
            options.keepBaseDirectory = true
        case "--fdd":
            options.floppies.append(value(arg))
        case "--hdd":
            options.hardDisks.append(value(arg))
        case "--cd":
            options.cd = value(arg)
        case "--keys":
            do {
                options.keys = try KeyScript(value(arg))
            } catch {
                fail("--keys: \(error)")
            }
        case "--mouse":
            do {
                options.mouse = try MouseScript(value(arg))
            } catch {
                fail("--mouse: \(error)")
            }
        case "--wav":
            options.wav = value(arg)
        case "--shot-every":
            guard let n = Int(value(arg)), n > 0 else { fail("--shot-every needs a positive number") }
            options.shotEvery = n
        case "--shot-dir":
            options.shotDirectory = value(arg)
        case "--realtime":
            options.realtime = true
        case "--no-wait":
            options.realtime = false
        case "--model":
            switch value(arg).lowercased() {
            case "vx": options.model = .vx
            case "vm": options.model = .vm
            case "epson": options.model = .epson
            default: fail("unknown model")
            }
        case "--multiplier":
            guard let n = UInt32(value(arg)), n > 0 else { fail("--multiplier needs a positive number") }
            options.multiplier = n
        case "--deterministic":
            options.deterministic = true
        case "--hash":
            options.printHash = true
        case "--print-text":
            options.printText = true
        case "--write-test-floppy":
            options.testFloppy = value(arg)
        case "--tone":
            guard let hz = Int(value(arg)), (20...20000).contains(hz) else { fail("--tone needs 20...20000 Hz") }
            options.toneHz = hz
        case "--ssg-tone":
            guard let hz = Int(value(arg)), (20...20000).contains(hz) else { fail("--ssg-tone needs 20...20000 Hz") }
            options.ssgToneHz = hz
        case "--fm-tone":
            guard let hz = Int(value(arg)), (20...8000).contains(hz) else { fail("--fm-tone needs 20...8000 Hz") }
            options.fmToneHz = hz
        case "--midi-note":
            options.midiNote = true
        case "--soundfont":
            options.soundFont = value(arg)
        case "--write-test-soundfont":
            options.testSoundFont = value(arg)
        case "--sample-rate":
            guard let hz = UInt32(value(arg)), [11025, 22050, 44100, 48000, 88200, 96000].contains(hz) else {
                fail("--sample-rate needs 11025, 22050, 44100, 48000, 88200 or 96000")
            }
            options.sampleRate = hz
        case "-h", "--help":
            print(usage)
            exit(0)
        default:
            fail("unknown option \(arg)\n\(usage)")
        }
    }
    if options.floppies.count > 4 {
        fail("at most 4 floppy images")
    }
    if options.hardDisks.count > 7 {
        fail("at most 7 hard disk images")
    }
    if options.midiNote && (options.ssgToneHz != nil || options.fmToneHz != nil) {
        fail("--midi-note cannot be combined with --ssg-tone or --fm-tone")
    }
    if options.core == .pc9801, options.cd != nil {
        fail("--cd: the PC-9801 machine (--core pc9801) has no CD-ROM drive")
    }
    return options
}

func printError(_ message: String) {
    FileHandle.standardError.write(Data("np2a-headless: \(message)\n".utf8))
}

/// Writes 16-bit stereo PCM to a WAV file as it arrives.
final class WAVWriter {
    private let handle: FileHandle
    private var dataBytes: UInt64 = 0

    init(url: URL, sampleRate: Int) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        guard FileManager.default.createFile(atPath: url.path, contents: nil) else {
            throw CocoaError(.fileWriteUnknown, userInfo: [NSFilePathErrorKey: url.path])
        }
        handle = try FileHandle(forWritingTo: url)
        try handle.write(contentsOf: Self.header(sampleRate: sampleRate, dataBytes: 0))
        self.sampleRate = sampleRate
    }

    private let sampleRate: Int

    private static func header(sampleRate: Int, dataBytes: UInt64) -> Data {
        var data = Data()
        func u32(_ v: UInt32) { withUnsafeBytes(of: v.littleEndian) { data.append(contentsOf: $0) } }
        func u16(_ v: UInt16) { withUnsafeBytes(of: v.littleEndian) { data.append(contentsOf: $0) } }
        let size = UInt32(clamping: dataBytes)
        data.append(contentsOf: Array("RIFF".utf8)); u32(36 &+ size)
        data.append(contentsOf: Array("WAVE".utf8))
        data.append(contentsOf: Array("fmt ".utf8)); u32(16)
        u16(1); u16(2); u32(UInt32(sampleRate)); u32(UInt32(sampleRate * 4)); u16(4); u16(16)
        data.append(contentsOf: Array("data".utf8)); u32(size)
        return data
    }

    func append(_ samples: UnsafeBufferPointer<Int16>) throws {
        guard !samples.isEmpty else { return }
        let bytes = UnsafeRawBufferPointer(samples)
        try handle.write(contentsOf: Data(bytes))
        dataBytes += UInt64(bytes.count)
    }

    func close() throws {
        try handle.seek(toOffset: 0)
        try handle.write(contentsOf: Self.header(sampleRate: sampleRate, dataBytes: dataBytes))
        try handle.close()
    }
}

/// Hard disk slots for --hdd in order (see DiskSlot.attachOrder).
func hardDiskSlots(_ core: EmulatorCore) -> [DiskSlot] {
    DiskSlot.attachOrder(ideTypes: DiskSlot.ideTypeKeys.map { core.setting($0) }, kind: core.kind)
}

func level(_ value: Double) -> String {
    let db = AudioLevelMeter.Level.decibels(value)
    return String(format: "%.4f (%@ dBFS)", value, db.isFinite ? String(format: "%.1f", db) : "-inf")
}

func textRows(_ core: EmulatorCore) -> [(Int, String)] {
    guard let vram = try? core.readMemory(address: 0xA0000, count: 25 * 160) else { return [] }
    return (0..<25).compactMap { row in
        let text = TestDisks.text(fromTextVRAM: Array(vram[(row * 160)..<(row * 160 + 160)]))
        return text.trimmingCharacters(in: .whitespaces).isEmpty ? nil : (row, text)
    }
}

func run(options: Options, baseURL: URL) -> Int32 {
    var configuration = EmulatorConfiguration(baseDirectory: baseURL)
    configuration.deterministic = options.deterministic
    configuration.model = options.model
    configuration.cpuMultiplier = options.multiplier
    configuration.sampleRate = options.sampleRate
    configuration.romDirectory = options.romDirectory.map { URL(fileURLWithPath: $0, isDirectory: true) }

    let frames = options.frames ?? 600
    let core: EmulatorCore
    do {
        core = try EmulatorCore(configuration: configuration, kind: options.core)
    } catch {
        printError("cannot start the emulator: \(error)")
        return 1
    }
    for (drive, path) in options.floppies.enumerated() {
        do {
            try core.insertFloppy(drive: drive, url: URL(fileURLWithPath: path))
        } catch {
            printError("cannot insert \(path): \(error)")
            return 1
        }
    }
    if !options.hardDisks.isEmpty {
        let slots = DiskSlot.assign(options.hardDisks.map { URL(fileURLWithPath: $0) }, to: hardDiskSlots(core))
        for (path, slot) in zip(options.hardDisks, slots) {
            guard let slot else {
                printError("no compatible hard disk slot for \(path)")
                return 1
            }
            do {
                try core.setHardDisk(slot, url: URL(fileURLWithPath: path))
                print("hard disk \(slot): \(path)")
            } catch {
                printError("cannot attach \(path) as \(slot): \(error)")
                return 1
            }
        }
        core.reset()
    }
    if let cd = options.cd {
        do {
            try core.setCD(url: URL(fileURLWithPath: cd))
        } catch {
            printError("cannot insert \(cd) into the CD-ROM drive: \(error)")
            return 1
        }
    }
    if let path = options.soundFont {
        guard EmulatorCore.hasFeature(.midi, kind: options.core) else {
            printError("--soundfont: this build has no MIDI output (NP2A_MIDI=0)")
            return 1
        }
        do {
            try core.setSetting("sf2_file", to: URL(fileURLWithPath: path).path)
        } catch {
            printError("cannot set the SoundFont \(path): \(error)")
            return 1
        }
        if let status = try? core.midiStatus(), status.soundFont != .loaded {
            printError("SoundFont \(path) not usable (\(status.soundFont)): \(status.detail)")
        }
    }

    let sampleRate = core.audioSampleRate
    var wav: WAVWriter?
    if let path = options.wav {
        do {
            wav = try WAVWriter(url: URL(fileURLWithPath: path), sampleRate: sampleRate)
        } catch {
            printError("cannot write \(path): \(error.localizedDescription)")
            return 1
        }
    }
    let shotDirectory = URL(fileURLWithPath: options.shotDirectory ?? "shots", isDirectory: true)
    if options.shotEvery > 0 {
        try? FileManager.default.createDirectory(at: shotDirectory, withIntermediateDirectories: true)
    }

    var keys = KeyScript.Cursor(options.keys)
    let mouseSteps = options.mouse?.steps ?? []
    var nextMouse = 0
    var mouseLeft = false
    var mouseRight = false
    var shots: [String] = []

    var audio = [Int16](repeating: 0, count: 8192 * 2)
    var audioFrames = 0
    var audioHash: UInt64 = 0xcbf2_9ce4_8422_2325
    var meter = AudioLevelMeter()
    var failed = false
    let start = Date()
    var deadline = DispatchTime.now().uptimeNanoseconds
    for _ in 0..<frames {
        let ran = core.frameCount
        for step in keys.take(through: ran) {
            if step.isDown { EmulatorCore.keyDown(step.code) } else { EmulatorCore.keyUp(step.code) }
        }
        for step in options.mouse?.steps(from: &nextMouse, through: ran) ?? [] {
            switch step.action {
            case .move(let dx, let dy):
                EmulatorCore.mouseMove(dx: dx, dy: dy)
            case .left(let down):
                mouseLeft = down
                EmulatorCore.mouseButtons(left: mouseLeft, right: mouseRight)
            case .right(let down):
                mouseRight = down
                EmulatorCore.mouseButtons(left: mouseLeft, right: mouseRight)
            }
        }

        let before = core.emulatedTimeNanoseconds
        core.runFrame()
        let duration = core.emulatedTimeNanoseconds &- before
        let frameIndex = Int(core.frameCount) - 1

        // Keep the audio queue drained, as an audio device would.
        while EmulatorCore.audioAvailable > 0 {
            let n = audio.withUnsafeMutableBufferPointer {
                EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 8192)
            }
            if n == 0 { break }
            for i in 0..<(n * 2) {
                audioHash ^= UInt64(UInt16(bitPattern: audio[i]))
                audioHash = audioHash &* 0x0000_0100_0000_01b3
            }
            meter.add(audio[0..<(n * 2)], window: frameIndex / 1000)
            if let writer = wav {
                do {
                    try audio.withUnsafeBufferPointer { try writer.append(UnsafeBufferPointer(rebasing: $0[0..<(n * 2)])) }
                } catch {
                    printError("WAV write failed: \(error.localizedDescription)")
                    wav = nil
                    failed = true
                }
            }
            audioFrames += n
        }

        if options.shotEvery > 0, core.frameCount % UInt64(options.shotEvery) == 0 {
            let url = shotDirectory.appending(path: String(format: "frame-%06llu.png", core.frameCount))
            if let png = try? core.withFramebuffer({ $0.pngData() }), (try? png.write(to: url)) != nil {
                shots.append(url.path)
            } else {
                printError("cannot write \(url.path)")
                failed = true
            }
        }

        if options.realtime {
            deadline &+= duration
            let now = DispatchTime.now().uptimeNanoseconds
            if deadline > now {
                Thread.sleep(forTimeInterval: Double(deadline - now) / 1e9)
            } else if now - deadline > 100_000_000 {
                deadline = now
            }
        }
    }
    let elapsed = Date().timeIntervalSince(start)
    // Release what the scripts still hold.
    EmulatorCore.releaseAllKeys()
    if mouseLeft || mouseRight { EmulatorCore.mouseButtons(left: false, right: false) }
    do {
        try wav?.close()
    } catch {
        printError("WAV write failed: \(error.localizedDescription)")
        failed = true
    }

    while let message = core.pollMessage() {
        print("message: [\(message.title)] \(message.text)")
    }

    let outputURL = URL(fileURLWithPath: options.output ?? "np2a-headless.png")
    do {
        let (png, width, height, frameHash) = try core.withFramebuffer { fb in
            (fb.pngData(), fb.width, fb.height, fb.contentHash())
        }
        guard let png else {
            printError("PNG encoding failed")
            return 1
        }
        try FileManager.default.createDirectory(
            at: outputURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        try png.write(to: outputURL)
        print("NP2kai \(EmulatorCore.coreVersion(kind: core.kind)); machine type \(core.kind.rawValue)")
        print(String(format: "ran %d frames in %.2f s (%@); emulated %.2f s; screen %dx%d",
                     frames, elapsed, options.realtime ? "real time" : "no wait",
                     Double(core.emulatedTimeNanoseconds) / 1e9, width, height))
        let overall = meter.overall
        print("audio: \(audioFrames) frames at \(sampleRate) Hz; peak \(level(overall.peak)); RMS \(level(overall.rms))")
        for window in meter.allWindows {
            let first = window.index * 1000
            let last = min(first + 999, frames - 1)
            print("audio frames \(first)-\(last): peak \(level(window.level.peak)); RMS \(level(window.level.rms))")
        }
        if options.soundFont != nil, let midi = try? core.midiStatus() {
            let ports = MIDIStatus.Port.allCases.filter { midi.ports.contains($0) }.map { "\($0)" }
            let dropped = MIDIStatus.Port.allCases.filter { midi.dropped.contains($0) }.map { "\($0)" }
            print("midi: SoundFont \(midi.soundFont) \"\(midi.name)\"; ports [\(ports.joined(separator: ", "))]; "
                  + "\(midi.bytes) bytes; \(midi.activeVoices) voices; dropped [\(dropped.joined(separator: ", "))]")
        }
        if !options.keys.isEmpty {
            print("keys: \(options.keys.events.count) strokes, \(keys.position) of \(keys.steps.count) key events sent")
        }
        if !mouseSteps.isEmpty {
            print("mouse: \(nextMouse) of \(mouseSteps.count) events sent")
        }
        if let path = options.wav, !failed {
            print("wrote \(path)")
        }
        if !shots.isEmpty {
            print("screenshots: \(shots.count) in \(shotDirectory.path)")
        }
        if options.printText {
            for (row, text) in textRows(core) {
                print(String(format: "text row %2d: ", row) + text)
            }
        }
        if options.printHash {
            print(String(format: "frame hash %016llx audio hash %016llx", frameHash, audioHash))
        }
        print("wrote \(outputURL.path)")
    } catch {
        printError("\(error)")
        return 1
    }
    return failed ? 1 : 0
}

// MARK: Switch stress

/// The process's physical memory footprint in bytes (what Activity Monitor
/// shows as Memory), or 0 when it cannot be read.
func footprint() -> UInt64 {
    var info = task_vm_info_data_t()
    var count = mach_msg_type_number_t(MemoryLayout<task_vm_info_data_t>.size / MemoryLayout<natural_t>.size)
    let result = withUnsafeMutablePointer(to: &info) { pointer in
        pointer.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
            task_info(task_self_trap(), task_flavor_t(TASK_VM_INFO), $0, &count)
        }
    }
    return result == KERN_SUCCESS ? info.phys_footprint : 0
}

func megabytes(_ bytes: UInt64) -> String {
    String(format: "%.1f MB", Double(bytes) / 1_048_576)
}

/// --switch-stress: starts each machine type's core in turn, cycles times,
/// in one process, as switching the machine type does. Each start boots the
/// generated test floppy with a message of its own and checks it on the
/// screen; with --soundfont, also that the SoundFont loaded and the
/// MPU-PC98II has a synthesizer. Returns 1 on the first failure.
func switchStress(options: Options, baseURL: URL, cycles: Int) -> Int32 {
    let frames = options.frames ?? 300
    let floppies = Dictionary(uniqueKeysWithValues: CoreKind.allCases.map { kind in
        (kind, (url: baseURL.appending(path: "switch-stress-\(kind.rawValue).hdm"),
                message: "NP2A \(kind.rawValue.uppercased()) OK"))
    })
    for (_, floppy) in floppies {
        do {
            try TestDisks.writeBootFloppy(to: floppy.url, message: floppy.message)
        } catch {
            printError("cannot write \(floppy.url.path): \(error.localizedDescription)")
            return 1
        }
    }
    defer {
        for (_, floppy) in floppies { try? FileManager.default.removeItem(at: floppy.url) }
    }
    if options.soundFont != nil, !CoreKind.allCases.allSatisfy({ EmulatorCore.hasFeature(.midi, kind: $0) }) {
        printError("--soundfont: this build has no MIDI output (NP2A_MIDI=0)")
        return 1
    }
    // With --soundfont, an np2a.ini of the stress's own (in a directory it
    // removes) turns the MPU-PC98II on and names the SoundFont for both
    // machine types, so that each start loads it at the core's own first
    // reset.
    var stressBase = baseURL
    if let path = options.soundFont {
        stressBase = baseURL.appending(path: "switch-stress-settings", directoryHint: .isDirectory)
        let soundFont = URL(fileURLWithPath: path).path
        let ini = CoreKind.allCases.map { "[\($0.settingsSection)]\nUSEMPU98=true\nsf2_file=\(soundFont)\n" }.joined()
        do {
            try FileManager.default.createDirectory(at: stressBase, withIntermediateDirectories: true)
            try ini.write(to: stressBase.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
        } catch {
            printError("cannot write \(stressBase.path): \(error.localizedDescription)")
            return 1
        }
    }
    defer {
        if stressBase != baseURL { try? FileManager.default.removeItem(at: stressBase) }
    }
    var configuration = EmulatorConfiguration(baseDirectory: stressBase)
    configuration.deterministic = true
    // The ROM files of the base directory (or --rom-dir), as without
    // --soundfont.
    configuration.romDirectory = options.romDirectory.map { URL(fileURLWithPath: $0, isDirectory: true) } ?? baseURL
    configuration.loadSettings = true
    configuration.saveSettings = false

    let initial = footprint()
    var afterFirst: UInt64 = 0
    var peak = initial
    print("NP2kai \(EmulatorCore.coreVersion(kind: .pc9821)); switch stress: \(cycles) cycles of "
          + "\(CoreKind.allCases.map(\.rawValue).joined(separator: " then ")), \(frames) frames each"
          + (options.soundFont.map { "; SoundFont \($0)" } ?? ""))
    print("footprint at start: \(megabytes(initial))")
    let start = Date()
    func runCycle(_ cycle: Int) -> Int32 {
        for kind in CoreKind.allCases {
            let floppy = floppies[kind]!
            do {
                let core = try EmulatorCore(configuration: configuration, kind: kind)
                guard EmulatorCore.activeKind == kind else {
                    printError("cycle \(cycle), \(kind.rawValue): not the active core")
                    return 1
                }
                if let path = options.soundFont {
                    guard core.setting("USEMPU98") == "true", core.setting("sf2_file") == URL(fileURLWithPath: path).path else {
                        printError("cycle \(cycle), \(kind.rawValue): the SoundFont settings did not reach the core")
                        return 1
                    }
                }
                try core.insertFloppy(drive: 0, url: floppy.url)
                core.run(frames: frames)
                var audio = [Int16](repeating: 0, count: 8192 * 2)
                while EmulatorCore.audioAvailable > 0 {
                    let n = audio.withUnsafeMutableBufferPointer {
                        EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 8192)
                    }
                    if n == 0 { break }
                }
                let text = try core.readMemory(address: TestDisks.messageAddress, count: floppy.message.utf8.count * 2)
                guard TestDisks.text(fromTextVRAM: text) == floppy.message else {
                    printError("cycle \(cycle), \(kind.rawValue): the test floppy did not boot")
                    return 1
                }
                if options.soundFont != nil {
                    let status = try core.midiStatus()
                    guard status.soundFont == .loaded, status.synths.contains(.mpu98II) else {
                        printError("cycle \(cycle), \(kind.rawValue): SoundFont \(status.soundFont), "
                                   + "synthesizers \(status.synths.count): \(status.detail)")
                        return 1
                    }
                }
            } catch {
                printError("cycle \(cycle), \(kind.rawValue): \(error)")
                return 1
            }
            guard EmulatorCore.activeKind == nil else {
                printError("cycle \(cycle), \(kind.rawValue): a core is still active after it ended")
                return 1
            }
        }
        return 0
    }
    for cycle in 1...cycles {
        // This command has no application run loop. Drain temporary
        // Foundation objects before measuring what the cores retained.
        let status = autoreleasepool { runCycle(cycle) }
        if status != 0 { return status }
        let now = footprint()
        peak = max(peak, now)
        if cycle == 1 {
            afterFirst = now
            print("footprint after the first cycle: \(megabytes(now))")
        }
    }
    let end = footprint()
    print(String(format: "ran %d cycles (%d core starts) in %.1f s", cycles, cycles * 2, Date().timeIntervalSince(start)))
    print("footprint at the end: \(megabytes(end)); peak \(megabytes(peak)); "
          + String(format: "end minus after the first cycle: %+.1f MB",
                   (Double(end) - Double(afterFirst)) / 1_048_576))
    return 0
}

let options = parseOptions()
let fileManager = FileManager.default

if let path = options.testSoundFont {
    #if NP2A_MIDI
    do {
        try TestSoundFont.write(to: URL(fileURLWithPath: path))
    } catch {
        fail("cannot write \(path): \(error.localizedDescription)")
    }
    if options.testFloppy == nil {
        exit(0)
    }
    #else
    fail("--write-test-soundfont: this build has no MIDI output (NP2A_MIDI=0)")
    #endif
}

if let path = options.testFloppy {
    do {
        if options.midiNote {
            // The MPU-PC98II's command port E0D2h takes 3Fh (UART mode; a
            // repeat in UART mode is ignored), its data port E0D0h the
            // note-on bytes.
            let note: [UInt8] = [0x90, 69, 0x64]
            try TestDisks.writeBootFloppy(to: URL(fileURLWithPath: path),
                                          toneDivisor: options.toneHz.map { TestDisks.toneDivisor(hz: $0) },
                                          opnaWrites: note.map { TestDisks.OPNAWrite(0x3f, $0) },
                                          registerPorts: (0xe0d2, 0xe0d0))
            exit(0)
        }
        var writes: [TestDisks.OPNAWrite] = []
        if let hz = options.ssgToneHz {
            writes += TestDisks.ssgTone(period: TestDisks.ssgPeriod(hz: Double(hz)))
        }
        if let hz = options.fmToneHz {
            let setting = TestDisks.fmSetting(hz: Double(hz))
            writes += TestDisks.fmTone(fnum: setting.fnum, block: setting.block)
        }
        try TestDisks.writeBootFloppy(to: URL(fileURLWithPath: path),
                                      toneDivisor: options.toneHz.map { TestDisks.toneDivisor(hz: $0) },
                                      opnaWrites: writes)
    } catch {
        fail("cannot write \(path): \(error.localizedDescription)")
    }
    exit(0)
}

var temporaryBase: URL?
let baseURL: URL
if let dir = options.baseDirectory {
    baseURL = URL(fileURLWithPath: dir, isDirectory: true)
} else {
    let url = fileManager.temporaryDirectory
        .appendingPathComponent("np2a-headless-\(UUID().uuidString)", isDirectory: true)
    do {
        try fileManager.createDirectory(at: url, withIntermediateDirectories: true)
    } catch {
        fail("cannot create \(url.path): \(error)")
    }
    baseURL = url
    temporaryBase = url
}

let status = options.switchStress.map { switchStress(options: options, baseURL: baseURL, cycles: $0) }
    ?? run(options: options, baseURL: baseURL)
if let url = temporaryBase {
    if options.keepBaseDirectory {
        print("base directory kept: \(url.path)")
    } else {
        try? fileManager.removeItem(at: url)
    }
}
exit(status)
