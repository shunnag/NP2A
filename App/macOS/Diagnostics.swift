//
// Diagnostics.swift: Help > Copy Diagnostics (an Option-key alternate).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import CoreAudio
import Foundation
import NP2Kit

/// A plain-text report for bug reports: versions, the Mac, the renderer and
/// audio output, the machine settings and the session state. It is in
/// English on purpose (it is read by developers) and holds no user name and
/// no file outside the app's container: disk images appear only by kind
/// (file extension), the output device by its connection type, and paths
/// in the container start with ~.
@MainActor
enum Diagnostics {
    static func copy(model: AppModel) async {
        let text = await report(model: model)
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(text, forType: .string)
        model.show(String(localized: "Diagnostics Copied"),
                   String(localized: "Paste them into your bug report. They contain no user name and no names of your disk images."))
    }

    static func report(model: AppModel) async -> String {
        let session = model.session
        var lines: [String] = []
        func add(_ key: String, _ value: Any?) {
            lines.append("\(key): \(value.map { "\($0)" } ?? "-")")
        }
        func section(_ title: String) {
            lines.append("")
            lines.append("[\(title)]")
        }

        lines.append("NP2A diagnostics")
        add("App", NP2AApp.version)
        #if DEBUG
        add("Build", "Debug")
        #else
        add("Build", "Release")
        #endif
        let machine = model.machineType
        add("Machine type", machine.rawValue)
        add("Core", "NP2kai \(EmulatorCore.coreVersion(kind: machine)), facade API \(EmulatorCore.apiVersion(kind: machine))")
        add("NeiroKit", EmulatorCore.neiroKitVersion(kind: machine) ?? "not included")
        add("Core features", "ymfm-fix, fmgen \(EmulatorCore.hasFeature(.fmgen, kind: machine) ? "yes" : "no"), SB16 \(EmulatorCore.hasFeature(.soundBlaster16, kind: machine) ? "yes" : "no")")
        add("macOS", ProcessInfo.processInfo.operatingSystemVersionString)
        add("Mac model", sysctlString("hw.model"))
        add("Chip", sysctlString("machdep.cpu.brand_string"))
        add("Memory", ByteCountFormatter.string(fromByteCount: Int64(ProcessInfo.processInfo.physicalMemory), countStyle: .memory))
        add("Languages", Locale.preferredLanguages.prefix(3).joined(separator: ", "))
        add("Displays", NSScreen.screens.map { "\(Int($0.frame.width))x\(Int($0.frame.height)) @\($0.backingScaleFactor)x" }
            .joined(separator: ", "))

        section("Video")
        if let renderer = model.renderer {
            let r = renderer.info
            add("Renderer", "\(r.deviceName), \(r.pixelFormat), filter \(r.filter), aspect \(r.aspect)")
            let stats = renderer.statistics
            add("Window presentation", stats.firstWindowPresentationTime == nil ? "unconfirmed" : "confirmed")
            add("Renderer activity", "refreshes \(stats.ticks), idle \(stats.idleTicks), uploads \(stats.uploads), "
                + "replaced before upload \(stats.framesNotShown), draws \(stats.draws), window retries \(stats.windowRetries), "
                + "GPU busy \(stats.droppedBusy), no drawable \(stats.droppedNoDrawable)")
        } else {
            add("Renderer", "not created")
        }
        add("Screen", "\(session.screenSize.width)x\(session.screenSize.height)")
        if let frame = session.frameStore.inspectLatestFrame() {
            let rgb = switch frame.content {
            case .black: "all black"
            case .borderOnly: "colour only on the outermost row or column"
            case .nonBlack: "nonzero RGB"
            }
            add("Latest published frame", "#\(frame.sequence), \(frame.width)x\(frame.height), \(rgb)")
        } else {
            add("Latest published frame", "none")
        }

        section("Audio")
        add("Output device", outputDevice())
        if let audio = session.audio {
            let s = audio.statistics
            add("Output", "\(audio.sampleRate) Hz, target \(audio.targetQueuedFrames) frames, device latency "
                + String(format: "%.1f ms", audio.deviceLatency * 1000))
            add("Callback", "rendered \(s.renderedFrames), pulled \(s.pulledFrames), dropped \(s.droppedFrames), underruns \(s.underruns)")
            add("Level", String(format: "peak %.4f, RMS %.4f", s.peakLevel, s.rmsLevel))
        } else {
            add("Output", session.audioError.map { "failed: \($0)" } ?? "off")
        }
        add("Volume", model.preferences.isMuted ? "muted" : String(format: "%.0f %%", model.preferences.volume * 100))

        section("Session")
        add("State", "\(session.runState), speed mode \(session.speedMode)")
        add("Speed", String(format: "%.1f fps, %.0f %%, %d resyncs", session.framesPerSecond, session.speed * 100, session.resyncCount))
        add("Emulated time", String(format: "%.1f s", Double(session.emulatedNanoseconds) / 1e9))
        for (drive, floppy) in session.floppies.enumerated() {
            let state = floppy.path.map { "\(kind($0)), \(floppy.isReady ? "ready" : "not ready")\(floppy.isReadOnly ? ", read-only" : "")" }
            add("FDD\(drive + 1)", state ?? "empty")
        }
        add("CD-ROM drive", session.cdDrive.map { DiskSlotName.name(.ide($0), machine: session.kind) } ?? "none")
        add("CD-ROM", session.cdPath.map(kind) ?? "empty")
        // The SoundFont by its state only: its file name and title can name
        // a person.
        let midi = session.midi
        let ports = midi.ports.map { "\($0)" }.sorted().joined(separator: ", ")
        add("MIDI", "SoundFont \(midi.soundFont), problem \(midi.problem), ports \(ports.isEmpty ? "none" : ports)"
            + (midi.dropped.isEmpty ? "" : ", not mixed \(midi.dropped.map { "\($0)" }.sorted().joined(separator: ", "))"))
        for message in session.recentMessages.suffix(5) {
            add("Message", "[\(message.level)] \(scrubbed(message.title)): \(scrubbed(message.text))")
        }

        section("Machine settings")
        if session.isRunning, let report = session.romLoadStatus {
            let loaded = report.loadedSettings.joined(separator: ", ")
            add("External ROMs at reset", report.restored ? "restored state, sources unknown" :
                    (loaded.isEmpty ? "none" : loaded))
        }
        if session.isRunning, let values = try? await session.settings(EmulatorCore.settingKeys(kind: session.kind)) {
            for key in EmulatorCore.settingKeys(kind: session.kind) {
                guard let value = values[key], !value.isEmpty else { continue }
                add(key, value.contains("/") || value.contains("\\") ? kind(value) : value)
            }
        } else {
            add("Settings", "the machine is not running")
        }

        section("Preferences")
        let p = model.preferences
        add("Display", "filter \(p.filter), aspect \(p.aspect), integer scaling in full screen \(p.integerScalingInFullScreen)")
        add("Keyboard", "\(p.keyboardLayout) (effective \(p.effectiveLayout)), conversion keys \(p.conversionKeys)")
        add("Mouse", String(format: "speed %.2f, click to capture %@, seamless when uncaptured %@",
                            p.mouseSpeed, p.clickToCapture ? "on" : "off", p.seamlessMouse ? "on" : "off"))
        add("Gamepad", "\(p.gamepadMode)")
        add("Behaviour", "pause when inactive \(p.pauseWhenInactive), when minimised \(p.pauseWhenMinimized), remount floppies \(p.remountFloppies)")

        section("Files")
        add("Library", model.library.baseDirectory.path(percentEncoded: false))
        for rom in model.library.romStatus() {
            if rom.hasNameConflict {
                add(rom.name, "ambiguous case variants")
            } else if rom.isTooSmall, let count = rom.byteCount, let minimum = rom.minimumByteCount {
                add(rom.name, "too small (\(count) bytes, minimum \(minimum))")
            } else {
                add(rom.name, rom.isPresent ? "found" : "missing")
            }
        }
        return sanitized(lines.joined(separator: "\n")) + "\n"
    }

    /// Core messages can name files: replaces everything from a slash to the
    /// end of the line (paths can contain spaces) and quoted names.
    private static func scrubbed(_ text: String) -> String {
        text.replacing(/\/[^\n"“”'‘’「」]*/, with: "<path>")
            .replacing(/“[^”]*”|"[^"]*"|「[^」]*」|‘[^’]*’/, with: "<name>")
    }

    /// An image by kind only: "image (.d88)".
    private static func kind(_ path: String) -> String {
        let ext = URL(fileURLWithPath: path).pathExtension.lowercased()
        return ext.isEmpty ? "image" : "image (.\(ext))"
    }

    /// Replaces the home folder (and so the user name in it) with ~.
    private static func sanitized(_ text: String) -> String {
        var text = text
        var homes = [NSHomeDirectory()]
        if let entry = getpwuid(getuid()), let dir = entry.pointee.pw_dir {
            homes.append(String(cString: dir))
        }
        for home in homes.sorted(by: { $0.count > $1.count }) where home.count > 1 {
            text = text.replacingOccurrences(of: home, with: "~")
        }
        return text
    }

    private static func sysctlString(_ name: String) -> String? {
        var size = 0
        guard sysctlbyname(name, nil, &size, nil, 0) == 0, size > 0 else { return nil }
        var buffer = [UInt8](repeating: 0, count: size)
        guard sysctlbyname(name, &buffer, &size, nil, 0) == 0 else { return nil }
        return String(decoding: buffer.prefix { $0 != 0 }, as: UTF8.self)
    }

    /// The default output device by connection type and rate (its name can
    /// contain a person's name, as "Name's AirPods" does).
    private static func outputDevice() -> String {
        var device = AudioObjectID(kAudioObjectUnknown)
        var size = UInt32(MemoryLayout<AudioObjectID>.size)
        var address = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultOutputDevice,
                                                 mScope: kAudioObjectPropertyScopeGlobal,
                                                 mElement: kAudioObjectPropertyElementMain)
        guard AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &address, 0, nil, &size, &device) == noErr,
              device != kAudioObjectUnknown else { return "none" }
        var transport: UInt32 = 0
        size = UInt32(MemoryLayout<UInt32>.size)
        address.mSelector = kAudioDevicePropertyTransportType
        let transportOK = AudioObjectGetPropertyData(device, &address, 0, nil, &size, &transport) == noErr
        var rate: Float64 = 0
        size = UInt32(MemoryLayout<Float64>.size)
        address.mSelector = kAudioDevicePropertyNominalSampleRate
        let rateOK = AudioObjectGetPropertyData(device, &address, 0, nil, &size, &rate) == noErr
        let kind = transportOK ? transportName(transport) : "unknown"
        return rateOK ? "\(kind), \(Int(rate)) Hz" : kind
    }

    private static func transportName(_ transport: UInt32) -> String {
        switch transport {
        case kAudioDeviceTransportTypeBuiltIn: "built-in"
        case kAudioDeviceTransportTypeBluetooth, kAudioDeviceTransportTypeBluetoothLE: "Bluetooth"
        case kAudioDeviceTransportTypeUSB: "USB"
        case kAudioDeviceTransportTypeHDMI: "HDMI"
        case kAudioDeviceTransportTypeDisplayPort: "DisplayPort"
        case kAudioDeviceTransportTypeAirPlay: "AirPlay"
        case kAudioDeviceTransportTypeThunderbolt: "Thunderbolt"
        case kAudioDeviceTransportTypeAggregate: "aggregate"
        case kAudioDeviceTransportTypeVirtual: "virtual"
        case kAudioDeviceTransportTypePCI: "PCI"
        case kAudioDeviceTransportTypeFireWire: "FireWire"
        default: String(format: "0x%08x", transport)
        }
    }
}
