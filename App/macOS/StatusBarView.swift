//
// StatusBarView.swift: the status bar at the bottom of the main window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

/// Sizes the status bar and the window sizing share.
enum StatusBarMetrics {
    /// Height of the bar, its top hairline included. The bar is laid out at
    /// exactly this height, and WindowSizing counts on it.
    static let height: CGFloat = 24
}

/// The line on the leading side of the status bar.
struct StatusMessage: Equatable {
    /// Changes whenever the message does (for the transition).
    var id: String
    var symbol: String
    var title: String
    /// Secondary text after the title, on the same line.
    var detail: String? = nil
    /// A notice or the mouse capture: the symbol takes the accent colour.
    var isProminent = false

    /// Title and detail, for the tooltip.
    var fullText: String { detail.map { "\(title)\n\($0)" } ?? title }
}

/// A floppy drive as the status bar shows it.
struct FloppyStatus: Equatable, Identifiable {
    var drive: Int
    /// File name of the disk in the drive, nil when it is empty.
    var name: String?
    var id: Int { drive }
}

/// The CD-ROM drive (only on machines that have one).
struct CDStatus: Equatable {
    /// File name of the disc in the drive, nil when it is empty.
    var name: String?
}

/// The sound output.
struct AudioStatus: Equatable {
    /// Sample rate of the output, nil while there is none.
    var sampleRate: Int?
    var isMuted: Bool
    /// The output could not start; the emulator runs without sound.
    var isUnavailable: Bool
}

/// Mouse capture.
struct MouseStatus: Equatable {
    var isCaptured: Bool
    /// A click on the screen captures the mouse.
    var clickToCapture: Bool
}

/// The status bar of the main window: reads the model and hands the
/// pieces to StatusBarContent. Everything it reads changes rarely; what
/// changes every frame goes through the sampler.
struct StatusBarView: View {
    let model: AppModel
    @State private var sampler = StatusBarSampler()

    var body: some View {
        let session = model.session
        StatusBarContent(
            message: model.statusMessage,
            floppies: Self.floppies(session.floppies),
            cd: session.cdDrive == nil ? nil : CDStatus(name: session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent }),
            hardDisks: model.hardDiskSummary,
            audio: AudioStatus(sampleRate: session.audio?.sampleRate, isMuted: model.preferences.isMuted,
                               isUnavailable: session.audio == nil && session.audioError != nil),
            isRunning: model.isRunning,
            mouse: MouseStatus(isCaptured: model.input.isMouseCaptured, clickToCapture: model.preferences.clickToCapture),
            sampler: sampler)
        .task {
            await sampler.run(session: session, keyboard: model.input.keyboard)
        }
    }

    /// Drives 1 and 2 always (the pair a PC-98 has), 3 and 4 while they
    /// hold a disk.
    static func floppies(_ drives: [FloppyDriveState]) -> [FloppyStatus] {
        drives.indices.compactMap { drive in
            let name = drives[drive].url?.lastPathComponent
            return drive < 2 || name != nil ? FloppyStatus(drive: drive, name: name) : nil
        }
    }
}

/// How much the right side shows: everything, or less where the window is
/// too narrow for it next to the message.
enum StatusBarDetail {
    case full, compact, minimal
}

/// The bar itself, from plain values (and the sampler).
struct StatusBarContent: View {
    let message: StatusMessage?
    let floppies: [FloppyStatus]
    let cd: CDStatus?
    /// Attached hard disk images, one line per slot.
    var hardDisks: [String] = []
    let audio: AudioStatus
    let isRunning: Bool
    let mouse: MouseStatus
    let sampler: StatusBarSampler
    @Environment(\.appearsActive) private var appearsActive

    var body: some View {
        ViewThatFits(in: .horizontal) {
            row(.full)
            row(.compact)
            row(.minimal)
        }
        .opacity(appearsActive ? 1 : 0.55)
        .padding(.horizontal, 10)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(.bar)
        .overlay(alignment: .top) {
            Divider()
        }
        .font(.subheadline)
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Status Bar")
    }

    private func row(_ detail: StatusBarDetail) -> StatusBarRow {
        StatusBarRow(detail: detail, message: message, floppies: floppies, cd: cd, hardDisks: hardDisks,
                     audio: audio, isRunning: isRunning, mouse: mouse, sampler: sampler)
    }
}

/// The message, then the status items.
struct StatusBarRow: View {
    let detail: StatusBarDetail
    let message: StatusMessage?
    let floppies: [FloppyStatus]
    let cd: CDStatus?
    let hardDisks: [String]
    let audio: AudioStatus
    let isRunning: Bool
    let mouse: MouseStatus
    let sampler: StatusBarSampler

    var body: some View {
        HStack(spacing: 12) {
            StatusMessageView(message: message)
                .frame(maxWidth: .infinity, alignment: .leading)
            HStack(spacing: 10) {
                HStack(spacing: 9) {
                    ForEach(floppies) { floppy in
                        FloppyItem(status: floppy, sampler: sampler)
                    }
                    HardDiskItem(images: hardDisks, sampler: sampler)
                    if let cd {
                        CDItem(status: cd, sampler: sampler)
                    }
                }
                StatusSeparator()
                SpeedItem(isRunning: isRunning, showsFrameRate: detail == .full, sampler: sampler)
                if detail != .minimal {
                    StatusSeparator()
                    AudioItem(status: audio, showsRate: detail == .full)
                    StatusSeparator()
                    LockItem(legend: "CAPS", lamp: .capsLock, name: "Caps Lock",
                             onHelp: "Caps Lock is on", offHelp: "Caps Lock is off", sampler: sampler)
                    LockItem(legend: "カナ", lamp: .kanaLock, name: "Kana Lock",
                             onHelp: "Kana Lock is on", offHelp: "Kana Lock is off", sampler: sampler)
                    MouseItem(status: mouse)
                }
            }
            .fixedSize()
        }
    }
}

/// The message area: fades from one message to the next.
struct StatusMessageView: View {
    let message: StatusMessage?

    var body: some View {
        ZStack(alignment: .leading) {
            if let message {
                StatusMessageLabel(message: message)
                    .id(message.id)
                    .transition(.opacity)
            }
        }
        .animation(.easeInOut(duration: 0.25), value: message?.id)
    }
}

struct StatusMessageLabel: View {
    let message: StatusMessage

    var body: some View {
        HStack(spacing: 5) {
            Image(systemName: message.symbol)
                .foregroundStyle(message.isProminent ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
                .accessibilityHidden(true)
            Text(message.title)
                .foregroundStyle(message.isProminent ? HierarchicalShapeStyle.primary : .secondary)
                .layoutPriority(1)
            if let detail = message.detail {
                Text(detail)
                    .foregroundStyle(.secondary)
            }
        }
        .lineLimit(1)
        .truncationMode(.tail)
        .help(message.fullText)
        .accessibilityElement(children: .combine)
    }
}

/// A thin vertical line between groups of items.
struct StatusSeparator: View {
    var body: some View {
        Divider()
            .frame(height: 12)
    }
}

/// An access or lock lamp: filled when lit, an empty ring when not, so that
/// it does not depend on colour alone.
struct StatusLamp: View {
    let isOn: Bool
    let color: Color
    @Environment(\.colorSchemeContrast) private var contrast

    var body: some View {
        Circle()
            .fill(isOn ? color : Color.clear)
            .overlay {
                Circle()
                    .strokeBorder(isOn ? AnyShapeStyle(color) : ringStyle, lineWidth: 1)
            }
            .frame(width: 7, height: 7)
            .accessibilityHidden(true)
    }

    private var ringStyle: AnyShapeStyle {
        contrast == .increased ? AnyShapeStyle(.primary) : AnyShapeStyle(.tertiary)
    }
}

/// A lamp that follows the sampler (only it updates when the lamp changes).
struct SampledLamp: View {
    let lamp: StatusLampSource
    let sampler: StatusBarSampler

    var body: some View {
        StatusLamp(isOn: sampler.isOn(lamp), color: lamp.color)
    }
}

struct FloppyItem: View {
    let status: FloppyStatus
    let sampler: StatusBarSampler

    var body: some View {
        HStack(spacing: 3) {
            Image(systemName: status.name == nil ? "opticaldiscdrive" : "opticaldiscdrive.fill")
            Text(status.drive + 1, format: .number)
                .monospacedDigit()
            SampledLamp(lamp: .floppy(status.drive), sampler: sampler)
        }
        .foregroundStyle(.secondary)
        .help(status.name.map { Text($0) } ?? Text("Drive \(status.drive + 1) is empty"))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text("Floppy drive \(status.drive + 1)"))
        .accessibilityValue(status.name.map { Text($0) } ?? Text("Empty"))
    }
}

/// One lamp for all hard disks (SASI/IDE and SCSI; not the CD-ROM drive);
/// the tooltip lists the attached images.
struct HardDiskItem: View {
    let images: [String]
    let sampler: StatusBarSampler

    var body: some View {
        HStack(spacing: 3) {
            Image(systemName: images.isEmpty ? "internaldrive" : "internaldrive.fill")
            SampledLamp(lamp: .hardDisk, sampler: sampler)
        }
        .foregroundStyle(.secondary)
        .help([String(localized: "Hard disk activity"),
               images.isEmpty ? String(localized: "No hard disk images") : images.joined(separator: "\n")]
            .joined(separator: "\n"))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Hard disk activity")
        .accessibilityValue(Text(images.isEmpty ? String(localized: "No hard disk images")
                                                : images.joined(separator: ", ")))
    }
}

struct CDItem: View {
    let status: CDStatus
    let sampler: StatusBarSampler

    var body: some View {
        HStack(spacing: 3) {
            Image(systemName: status.name == nil ? "opticaldisc" : "opticaldisc.fill")
            SampledLamp(lamp: .cd, sampler: sampler)
        }
        .foregroundStyle(.secondary)
        .help(status.name.map { Text($0) } ?? Text("CD-ROM drive"))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("CD-ROM drive")
        .accessibilityValue(status.name.map { Text($0) } ?? Text("Empty"))
    }
}

/// Speed in percent and, with room, the frame rate.
struct SpeedItem: View {
    let isRunning: Bool
    let showsFrameRate: Bool
    let sampler: StatusBarSampler

    var body: some View {
        let speed = Double(sampler.speedPercent) / 100
        let fps = sampler.framesPerSecond
        HStack(spacing: 4) {
            Image(systemName: "speedometer")
                .foregroundStyle(.secondary)
            if isRunning {
                // The hidden widest values keep the width steady.
                ZStack(alignment: .trailing) {
                    Text(9.99, format: .percent.precision(.fractionLength(0))).hidden()
                    Text(speed, format: .percent.precision(.fractionLength(0)))
                }
                if showsFrameRate {
                    ZStack(alignment: .trailing) {
                        Text("\(88.8, format: .number.precision(.fractionLength(1))) fps").hidden()
                        Text("\(fps, format: .number.precision(.fractionLength(1))) fps")
                    }
                    .foregroundStyle(.secondary)
                }
            } else {
                Text(verbatim: "–")
                    .foregroundStyle(.secondary)
            }
        }
        .monospacedDigit()
        .help("Emulation speed and frame rate")
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Speed")
        .accessibilityValue(isRunning
            ? Text("\(sampler.speedPercent) percent, \(fps, format: .number.precision(.fractionLength(1))) frames per second")
            : Text("Not running"))
    }
}

struct AudioItem: View {
    let status: AudioStatus
    let showsRate: Bool

    var body: some View {
        HStack(spacing: 4) {
            Image(systemName: symbol)
            if showsRate, let rate = status.sampleRate {
                Text(Self.rateText(rate))
                    .monospacedDigit()
            }
        }
        .foregroundStyle(.secondary)
        .help(description)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Sound")
        .accessibilityValue(description)
    }

    private var symbol: String {
        if status.isUnavailable { return "speaker.badge.exclamationmark.fill" }
        return status.isMuted ? "speaker.slash.fill" : "speaker.wave.2.fill"
    }

    private var description: Text {
        if status.isUnavailable { return Text("The emulator runs without sound.") }
        guard let rate = status.sampleRate else { return Text("Sound") }
        let text = Self.rateText(rate)
        return status.isMuted ? Text("Muted (sound output at \(text))") : Text("Sound output at \(text)")
    }

    /// 44100 Hz as "44.1 kHz".
    static func rateText(_ rate: Int) -> String {
        Measurement(value: Double(rate) / 1000, unit: UnitFrequency.kilohertz)
            .formatted(.measurement(width: .abbreviated, usage: .asProvided,
                                    numberFormatStyle: .number.precision(.fractionLength(0...2))))
    }
}

/// A keyboard lock lamp with the key's legend (PC-98 key legends stay
/// untranslated).
struct LockItem: View {
    let legend: String
    let lamp: StatusLampSource
    let name: LocalizedStringResource
    let onHelp: LocalizedStringResource
    let offHelp: LocalizedStringResource
    let sampler: StatusBarSampler

    var body: some View {
        let isOn = sampler.isOn(lamp)
        HStack(spacing: 3) {
            StatusLamp(isOn: isOn, color: lamp.color)
            Text(verbatim: legend)
                .foregroundStyle(isOn ? HierarchicalShapeStyle.primary : .secondary)
        }
        .help(Text(isOn ? onHelp : offHelp))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text(name))
        .accessibilityValue(isOn ? Text("On") : Text("Off"))
    }
}

struct MouseItem: View {
    let status: MouseStatus

    var body: some View {
        Image(systemName: status.isCaptured ? "computermouse.fill" : "computermouse")
            .foregroundStyle(status.isCaptured ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
            .help(help)
            .accessibilityLabel("Mouse Capture")
            .accessibilityValue(status.isCaptured ? Text("On") : Text("Off"))
    }

    private var help: Text {
        if status.isCaptured { return Text("Mouse captured. Press ⇧⌘M to release.") }
        return status.clickToCapture
            ? Text("Click the screen or press ⇧⌘M to capture the mouse.")
            : Text("Press ⇧⌘M to capture the mouse.")
    }
}

// MARK: - Previews

/// A sample bar under a strip of black standing in for the screen (use
/// the canvas's Color Scheme and Contrast variants for the appearances).
/// The sample texts are plain strings, not localized keys.
private struct StatusBarPreview: View {
    enum Scenario {
        case idle, mouseCaptured, notice, allLamps
    }

    let scenario: Scenario
    /// The window's width (640: Actual Size).
    var width: CGFloat = 860

    var body: some View {
        VStack(spacing: 0) {
            Color.black.frame(height: 48)
            content
                .frame(height: StatusBarMetrics.height)
        }
        .frame(width: width)
        .background(.windowBackground)
    }

    private var content: StatusBarContent {
        let captured: StatusMessage = StatusMessage(id: "captured", symbol: "cursorarrow.rays",
                                                    title: "Mouse captured. Press ⇧⌘M to release.", isProminent: true)
        let saved: StatusMessage = StatusMessage(id: "saved", symbol: "checkmark.circle", title: "State Saved",
                                                 detail: "Saved to slot 1.", isProminent: true)
        let twoDrives = [FloppyStatus(drive: 0, name: "Game Disk A.hdm"), FloppyStatus(drive: 1, name: nil)]
        let audio = AudioStatus(sampleRate: 44_100, isMuted: false, isUnavailable: false)
        switch scenario {
        case .idle:
            return StatusBarContent(message: nil, floppies: twoDrives, cd: nil, audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 100, framesPerSecond: 56.4))
        case .mouseCaptured:
            return StatusBarContent(message: captured, floppies: twoDrives, cd: nil, audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: true, clickToCapture: true),
                                    sampler: StatusBarSampler(floppyLamps: 0b01, speedPercent: 100, framesPerSecond: 56.4))
        case .notice:
            return StatusBarContent(message: saved, floppies: twoDrives, cd: CDStatus(name: nil), audio: audio,
                                    isRunning: true, mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 99, framesPerSecond: 56.3))
        case .allLamps:
            let four = (0..<4).map { FloppyStatus(drive: $0, name: "Disk \($0 + 1).d88") }
            return StatusBarContent(message: nil, floppies: four, cd: CDStatus(name: "Data.iso"),
                                    audio: AudioStatus(sampleRate: 48_000, isMuted: true, isUnavailable: false),
                                    isRunning: true, mouse: MouseStatus(isCaptured: true, clickToCapture: true),
                                    sampler: StatusBarSampler(floppyLamps: 0b1111, hardDiskLamp: true, cdLamp: true,
                                                              speedPercent: 100, framesPerSecond: 56.4,
                                                              capsLock: true, kanaLock: true))
        }
    }
}

#Preview("Idle") {
    StatusBarPreview(scenario: .idle)
}

#Preview("Mouse Captured") {
    StatusBarPreview(scenario: .mouseCaptured)
}

#Preview("Notice") {
    StatusBarPreview(scenario: .notice)
}

#Preview("All Lamps") {
    StatusBarPreview(scenario: .allLamps)
}

#Preview("Actual Size, Mouse Captured") {
    StatusBarPreview(scenario: .mouseCaptured, width: 640)
}

#Preview("Actual Size, All Lamps") {
    StatusBarPreview(scenario: .allLamps, width: 640)
}
