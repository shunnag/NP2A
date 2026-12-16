//
// np2a-headless: runs the emulator without a window and writes the last
// frame as PNG.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Kit

struct Options {
    var frames = 600
    var output: String?
    var baseDirectory: String?
    var keepBaseDirectory = false
    var floppies: [String] = []
    var deterministic = false
    var model: MachineModel?
    var multiplier: UInt32?
    var printHash = false
}

let usage = """
    usage: np2a-headless [options]

      --frames N          frames to run (default 600; one frame is about 1/56.4 s)
      --output PATH       PNG file for the last frame (default: np2a-headless.png)
      --base-dir DIR      directory with np2a.ini and optional ROM files
                          (default: a new empty temporary directory, removed at exit)
      --keep-base-dir     do not remove the temporary base directory
      --fdd PATH          insert a floppy image (repeat for drives 1, 2, 3)
      --model vx|vm|epson machine model
      --multiplier N      CPU clock multiplier
      --deterministic     derive host time inputs from emulated time
      --hash              print hashes of the last frame and of the audio
      --write-test-floppy PATH
                          write NP2A's generated boot test floppy (raw 2HD;
                          use the .hdm extension) and exit
      -h, --help          show this help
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
        case "--output", "-o":
            options.output = value(arg)
        case "--base-dir":
            options.baseDirectory = value(arg)
        case "--keep-base-dir":
            options.keepBaseDirectory = true
        case "--fdd":
            options.floppies.append(value(arg))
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
        case "--write-test-floppy":
            let path = value(arg)
            do {
                try TestDisks.writeBootFloppy(to: URL(fileURLWithPath: path))
            } catch {
                fail("cannot write \(path): \(error.localizedDescription)")
            }
            exit(0)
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
    return options
}

func printError(_ message: String) {
    FileHandle.standardError.write(Data("np2a-headless: \(message)\n".utf8))
}

func run(options: Options, baseURL: URL) -> Int32 {
    var configuration = EmulatorConfiguration(baseDirectory: baseURL)
    configuration.deterministic = options.deterministic
    configuration.model = options.model
    configuration.cpuMultiplier = options.multiplier

    let core: EmulatorCore
    do {
        core = try EmulatorCore(configuration: configuration)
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

    var audio = [Int16](repeating: 0, count: 8192 * 2)
    var audioFrames = 0
    var audioHash: UInt64 = 0xcbf2_9ce4_8422_2325
    let start = Date()
    for _ in 0..<options.frames {
        core.runFrame()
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
            audioFrames += n
        }
    }
    let elapsed = Date().timeIntervalSince(start)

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
        print("NP2kai \(EmulatorCore.coreVersion)")
        print(String(format: "ran %d frames in %.2f s; screen %dx%d; audio %d frames at %d Hz",
                     options.frames, elapsed, width, height, audioFrames, core.audioSampleRate))
        if options.printHash {
            print(String(format: "frame hash %016llx audio hash %016llx", frameHash, audioHash))
        }
        print("wrote \(outputURL.path)")
    } catch {
        printError("\(error)")
        return 1
    }
    return 0
}

let options = parseOptions()
let fileManager = FileManager.default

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

let status = run(options: options, baseURL: baseURL)
if let url = temporaryBase {
    if options.keepBaseDirectory {
        print("base directory kept: \(url.path)")
    } else {
        try? fileManager.removeItem(at: url)
    }
}
exit(status)
