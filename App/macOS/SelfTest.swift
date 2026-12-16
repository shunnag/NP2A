//
// SelfTest.swift: NP2A --selftest <output-dir> [--frames N] [--floppy <path>]
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import Foundation
import NP2Kit

/// Runs the real session, renderer and audio output for a number of frames
/// without any window or interaction, then writes screen.png (rendered by
/// the Metal renderer at the default window size and read back) and
/// report.json into the output directory, and exits: 0 on success, 1 on a
/// failed check, 2 on bad arguments, 3 on a timeout. Audio runs muted. The
/// base directory is a fresh temporary one, so user settings are untouched.
@MainActor
enum SelfTest {
    nonisolated static var isRequested: Bool {
        CommandLine.arguments.contains("--selftest")
    }

    struct Options {
        var output: URL
        var frames = 400
        var floppy: URL?
    }

    nonisolated static func parse(_ arguments: [String]) -> Options? {
        guard let index = arguments.firstIndex(of: "--selftest"), index + 1 < arguments.count else { return nil }
        var options = Options(output: URL(fileURLWithPath: arguments[index + 1], isDirectory: true))
        if let i = arguments.firstIndex(of: "--frames"), i + 1 < arguments.count, let n = Int(arguments[i + 1]), n > 0 {
            options.frames = n
        }
        if let i = arguments.firstIndex(of: "--floppy"), i + 1 < arguments.count {
            options.floppy = URL(fileURLWithPath: arguments[i + 1])
        }
        return options
    }

    static func run() {
        guard let options = parse(CommandLine.arguments) else {
            FileHandle.standardError.write(Data("usage: NP2A --selftest <output-dir> [--frames N] [--floppy <path>]\n".utf8))
            exit(2)
        }
        // Watchdog: never hang.
        DispatchQueue.global().asyncAfter(deadline: .now() + 25) {
            FileHandle.standardError.write(Data("selftest: timeout\n".utf8))
            exit(3)
        }
        Task {
            let code = await perform(options)
            exit(code)
        }
    }

    private static func perform(_ options: Options) async -> Int32 {
        var report: [String: Any] = [:]
        var failures: [String] = []
        let started = ContinuousClock.now

        let base = FileManager.default.temporaryDirectory
            .appendingPathComponent("NP2A-selftest-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: base) }
        let library = EmulatorLibrary(baseDirectory: base)
        do {
            try FileManager.default.createDirectory(at: options.output, withIntermediateDirectories: true)
            try library.prepare()
        } catch {
            FileHandle.standardError.write(Data("selftest: \(error.localizedDescription)\n".utf8))
            return 2
        }

        var configuration = library.configuration()
        configuration.loadSettings = false
        configuration.saveSettings = false
        configuration.sampleRate = 44100

        let session = EmulatorSession()
        let renderer: MetalScreenRenderer?
        do {
            renderer = try MetalScreenRenderer(frameStore: session.frameStore)
        } catch {
            renderer = nil
            failures.append("renderer: \(error)")
        }

        do {
            try await session.start(configuration: configuration,
                                    audio: AudioOutput.Options(isMuted: true),
                                    paused: options.floppy != nil)
        } catch {
            failures.append("start: \(error)")
            return finish(report: report, failures: failures, output: options.output)
        }
        report["coreVersion"] = EmulatorSession.coreVersion
        report["apiVersion"] = EmulatorCore.apiVersion
        report["baseDirectory"] = base.path

        if let floppy = options.floppy {
            do {
                try await session.insertFloppy(drive: 0, url: floppy, readOnly: true)
            } catch {
                failures.append("insert floppy: \(error)")
            }
            session.resume()
        }

        // Real-time run through the session's pacing.
        let runStart = ContinuousClock.now
        let reached = await session.waitForFrames(UInt64(options.frames), timeout: .seconds(20))
        let runTime = ContinuousClock.now - runStart
        let seconds = Double(runTime.components.seconds) + Double(runTime.components.attoseconds) / 1e18
        let frames = (try? await session.perform { $0.frameCount }) ?? session.frameCount
        if !reached { failures.append("only \(frames) of \(options.frames) frames ran") }
        report["framesRequested"] = options.frames
        report["framesRun"] = frames
        report["elapsedSeconds"] = seconds
        report["framesPerSecond"] = seconds > 0 ? Double(frames) / seconds : 0
        report["speedPercent"] = session.speed * 100
        report["sessionFramesPerSecond"] = session.framesPerSecond
        report["emulatedSeconds"] = Double(session.emulatedNanoseconds) / 1e9
        report["pacerResyncs"] = session.resyncCount

        // Audio.
        var audio: [String: Any] = ["requested": true, "muted": true]
        if let output = session.audio {
            let stats = output.statistics
            audio["started"] = true
            audio["sampleRate"] = output.sampleRate
            audio["targetQueuedFrames"] = output.targetQueuedFrames
            audio["deviceLatencySeconds"] = output.deviceLatency
            audio["renderedFrames"] = stats.renderedFrames
            audio["pulledFrames"] = stats.pulledFrames
            audio["droppedFrames"] = stats.droppedFrames
            audio["underruns"] = stats.underruns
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
            renderer.filter = .sharpBilinear
            renderer.aspect = .squarePixels
            let scale = NSScreen.main?.backingScaleFactor ?? 2
            let points = ScreenGeometry.zoomedSize(session.screenSize, aspect: renderer.aspect, zoom: 1.5)
            let pixels = CGSize(width: points.width * scale, height: points.height * scale)
            if let image = renderer.renderImage(pixelSize: pixels), let png = FrameImage.pngData(image) {
                let url = options.output.appending(path: "screen.png")
                do {
                    try png.write(to: url)
                    screen["png"] = url.path
                    screen["renderWidth"] = image.width
                    screen["renderHeight"] = image.height
                    screen["renderPoints"] = [points.width, points.height]
                    screen["backingScale"] = scale
                } catch {
                    failures.append("write screen.png: \(error.localizedDescription)")
                }
            } else {
                failures.append("Metal render failed")
            }
            let info = renderer.info
            report["renderer"] = ["device": info.deviceName, "pixelFormat": info.pixelFormat,
                                  "filter": info.filter, "aspect": info.aspect, "uploads": renderer.uploadCount]
        }
        // Text VRAM row 12 (where the test floppy writes its message).
        if let row = try? await session.readMemory(address: 0xa0000 + 12 * 160, count: 160) {
            let codes = stride(from: 0, to: row.count, by: 2).map { (0x20...0x7e).contains(row[$0]) ? row[$0] : UInt8(ascii: " ") }
            screen["textRow12"] = String(decoding: codes, as: UTF8.self).trimmingCharacters(in: .whitespaces)
        }
        report["screen"] = screen

        if let floppy = options.floppy {
            let state = session.floppies[0]
            report["floppy"] = ["path": floppy.path, "ready": state.isReady, "readOnly": state.isReadOnly,
                                "inserted": state.path != nil]
        }
        report["messages"] = session.recentMessages.map { ["level": "\($0.level)", "title": $0.title, "text": $0.text] }

        // Key mapping self-check.
        let keyFailures = await keyMappingCheck()
        report["keyMapping"] = ["checks": keyChecks.count + 1, "failures": keyFailures]
        failures += keyFailures

        await session.stop()
        let total = ContinuousClock.now - started
        report["totalSeconds"] = Double(total.components.seconds) + Double(total.components.attoseconds) / 1e18
        return finish(report: report, failures: failures, output: options.output)
    }

    private static func finish(report: [String: Any], failures: [String], output: URL) -> Int32 {
        var report = report
        report["result"] = failures.isEmpty ? "pass" : "fail"
        report["failures"] = failures
        if let data = try? JSONSerialization.data(withJSONObject: report, options: [.prettyPrinted, .sortedKeys]) {
            try? data.write(to: output.appending(path: "report.json"))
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
