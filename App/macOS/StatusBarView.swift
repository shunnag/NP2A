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
    /// What the bar shows where the title does not fit (it shows the title
    /// alone, without the detail, where there is no short title).
    var shortTitle: String? = nil
    /// A notice or the mouse capture: the symbol takes the accent colour.
    var isProminent = false
    /// A failure: the symbol takes the warning colour instead.
    var isWarning = false

    /// Title and detail, for the tooltip.
    var fullText: String { detail.map { "\(title)\n\($0)" } ?? title }

    /// The symbol's colour.
    var symbolStyle: AnyShapeStyle {
        if isWarning { return AnyShapeStyle(Color.yellow) }
        return isProminent ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary)
    }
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

/// The MIDI output (shown while a MIDI board is on).
struct MIDIBarStatus: Equatable {
    enum State: Equatable {
        /// No SoundFont is chosen: MIDI is silent.
        case none
        case loaded
        /// The SoundFont cannot be used, or a port is not mixed.
        case problem
    }

    var state: State
    /// The SoundFont's title (or its file name).
    var name: String?
    /// Why MIDI is silent (problem).
    var problem: String?

    init(state: State, name: String? = nil, problem: String? = nil) {
        self.state = state
        self.name = name
        self.problem = problem
    }

    /// The item, or nil while no MIDI board is on (or the build has no
    /// MIDI synthesizer).
    init?(_ display: MIDIDisplay, hasMIDI: Bool) {
        guard hasMIDI, display.hasBoard else { return nil }
        switch display.state {
        case .none: state = .none
        case .loaded: state = .loaded
        case .problem: state = .problem
        }
        name = display.title.isEmpty ? display.fileName : display.title
        problem = display.problem
    }
}

/// Mouse capture.
struct MouseStatus: Equatable {
    var isCaptured: Bool
    /// A click on the screen captures the mouse.
    var clickToCapture: Bool
    var seamless = false
}

/// The status bar of the main window: reads the model and hands the
/// pieces to StatusBarContent. Everything it reads changes rarely; what
/// changes every frame goes through the sampler.
struct StatusBarView: View {
    let model: AppModel
    @State private var sampler = StatusBarSampler()
    /// The output's last rate: a reset restarts the output, and the rate
    /// stays in the bar meanwhile instead of disappearing for a moment.
    @State private var lastSampleRate: Int?

    var body: some View {
        let session = model.session
        StatusBarContent(
            message: model.statusMessage,
            floppies: Self.floppies(session.floppies),
            cd: session.cdDrive == nil ? nil : CDStatus(name: session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent }),
            hardDisks: model.hardDiskSummary,
            hardDiskWarning: !model.hardDiskProblems.isEmpty,
            audio: AudioStatus(sampleRate: session.audio?.sampleRate ?? lastSampleRate, isMuted: model.preferences.isMuted,
                               isUnavailable: session.audio == nil && session.audioError != nil),
            midi: MIDIBarStatus(model.midiDisplay, hasMIDI: model.hasMIDI),
            isRunning: model.isRunning,
            mouse: MouseStatus(isCaptured: model.input.isMouseCaptured, clickToCapture: model.preferences.clickToCapture,
                               seamless: model.input.usesSeamlessMouse),
            sampler: sampler,
            machineType: model.machineType.displayName)
        .task {
            await sampler.run(session: session, keyboard: model.input.keyboard)
        }
        .onChange(of: session.audio?.sampleRate, initial: true) { _, rate in
            if let rate { lastSampleRate = rate }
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
/// too narrow for it next to the shortest form of the message. The items
/// go in this order: the frame rate, the sample rate, the lock lamps, then
/// sound and mouse; the message gives way first (StatusMessageSlot).
enum StatusBarDetail: CaseIterable {
    case full, noFrameRate, noSampleRate, noLocks, minimal

    var showsFrameRate: Bool { self == .full }
    var showsSampleRate: Bool { self == .full || self == .noFrameRate }
    var showsLocks: Bool { self != .noLocks && self != .minimal }
    var showsSoundAndMouse: Bool { self != .minimal }
}

/// The bar itself, from plain values (and the sampler).
struct StatusBarContent: View {
    let message: StatusMessage?
    let floppies: [FloppyStatus]
    let cd: CDStatus?
    /// Attached hard disk images, one line per slot.
    var hardDisks: [String] = []
    /// NP2A cannot open an attached hard disk image (the hard disk item
    /// carries a warning badge).
    var hardDiskWarning = false
    let audio: AudioStatus
    /// The MIDI output, while a MIDI board is on.
    var midi: MIDIBarStatus? = nil
    let isRunning: Bool
    let mouse: MouseStatus
    let sampler: StatusBarSampler
    /// The machine type's name, shown as a badge at the bar's end (nil:
    /// none).
    var machineType: String? = nil
    @Environment(\.appearsActive) private var appearsActive

    var body: some View {
        ViewThatFits(in: .horizontal) {
            row(.full)
            row(.noFrameRate)
            row(.noSampleRate)
            row(.noLocks)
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
                     hardDiskWarning: hardDiskWarning, audio: audio, midi: midi, isRunning: isRunning, mouse: mouse,
                     sampler: sampler, machineType: machineType)
    }
}

/// The message, then the status items.
struct StatusBarRow: View {
    let detail: StatusBarDetail
    let message: StatusMessage?
    let floppies: [FloppyStatus]
    let cd: CDStatus?
    let hardDisks: [String]
    let hardDiskWarning: Bool
    let audio: AudioStatus
    var midi: MIDIBarStatus? = nil
    let isRunning: Bool
    let mouse: MouseStatus
    let sampler: StatusBarSampler
    var machineType: String? = nil

    var body: some View {
        HStack(spacing: 12) {
            StatusMessageView(message: message)
                .frame(maxWidth: .infinity, alignment: .leading)
                .layoutPriority(-1)
            HStack(spacing: 10) {
                HStack(spacing: 9) {
                    ForEach(floppies) { floppy in
                        FloppyItem(status: floppy, sampler: sampler)
                    }
                    HardDiskItem(images: hardDisks, hasWarning: hardDiskWarning, sampler: sampler)
                    if let cd {
                        CDItem(status: cd, sampler: sampler)
                    }
                }
                StatusSeparator()
                SpeedItem(isRunning: isRunning, showsFrameRate: detail.showsFrameRate, sampler: sampler)
                if detail.showsSoundAndMouse {
                    StatusSeparator()
                    AudioItem(status: audio, showsRate: detail.showsSampleRate)
                    if let midi {
                        MIDIItem(status: midi, sampler: sampler)
                    }
                    StatusSeparator()
                    if detail.showsLocks {
                        LockItem(legend: "CAPS", lamp: .capsLock, name: "Caps Lock",
                                 onHelp: "Caps Lock is on", offHelp: "Caps Lock is off", sampler: sampler)
                        LockItem(legend: "カナ", lamp: .kanaLock, name: "Kana Lock",
                                 onHelp: "Kana Lock is on", offHelp: "Kana Lock is off", sampler: sampler)
                        // Only while a key is latched, so that the bar
                        // keeps its width otherwise.
                        if !sampler.keyLocks.isEmpty {
                            KeyLocksItem(locks: sampler.keyLocks)
                        }
                    }
                    MouseItem(status: mouse)
                }
                if let machineType {
                    StatusSeparator()
                    MachineTypeItem(name: machineType)
                }
            }
            .fixedSize()
        }
    }
}

/// The mode NP2A runs, as a small badge (Settings > Machine and Machine >
/// Machine Mode change it).
struct MachineTypeItem: View {
    let name: String

    var body: some View {
        Text(verbatim: name)
            .font(.caption2.weight(.medium))
            .monospacedDigit()
            .foregroundStyle(.secondary)
            .padding(.horizontal, 4)
            .padding(.vertical, 1)
            .overlay(RoundedRectangle(cornerRadius: 3).strokeBorder(.tertiary, lineWidth: 1))
            .help(Text("Machine mode: \(name). Change it in Settings > Machine or the Machine menu.",
                       comment: "Tooltip of the status bar's mode badge. Argument: PC-9821 or PC-9801"))
            .accessibilityLabel(Text("Machine mode: \(name)", comment: "VoiceOver label of the status bar's mode badge. Argument: PC-9821 or PC-9801"))
    }
}

/// The message area: fades from one message to the next.
struct StatusMessageView: View {
    let message: StatusMessage?

    var body: some View {
        ZStack(alignment: .leading) {
            if let message {
                StatusMessageSlot(message: message)
                    .id(message.id)
                    .transition(.opacity)
            }
        }
        .animation(.easeInOut(duration: 0.25), value: message?.id)
    }
}

/// The message in the room the status items leave: the title and detail
/// where they fit; else the title and as much of the detail as fits, cut
/// short at the end; else the title, or the short form (the tooltip has the
/// whole text). For StatusBarContent's choice of items it counts only as
/// wide as its short form (at most minimumWidth), so that items drop only
/// when not even that fits.
struct StatusMessageSlot: View {
    let message: StatusMessage
    /// The narrowest the message may get before items give way.
    static let minimumWidth: CGFloat = 170

    var body: some View {
        StatusMessageSlotLayout(cap: Self.minimumWidth) {
            // ViewThatFits takes the first form whose ideal width fits; the
            // cut detail's ideal width is its minimum, so a long detail gets
            // the room there is instead of dropping out.
            ViewThatFits(in: .horizontal) {
                StatusMessageLabel(message: message, form: .full)
                StatusMessageLabel(message: message, form: .cutDetail)
                StatusMessageLabel(message: message, form: .title)
                StatusMessageLabel(message: message, form: .short)
            }
            // Measures the short form; never drawn.
            StatusMessageLabel(message: message, form: .short, measures: false)
                .hidden()
        }
        .modifier(StatusMessageMeasure(part: .slot))
        .help(message.fullText)
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isStaticText)
        .accessibilityLabel(Text(message.fullText))
    }
}

/// Lays out the message (first subview) in the width it is given; its
/// ideal width is that of the short form (second subview, hidden), capped.
struct StatusMessageSlotLayout: Layout {
    let cap: CGFloat

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        guard subviews.count == 2 else { return .zero }
        let short = subviews[1].sizeThatFits(.unspecified)
        switch proposal.width {
        case nil:
            return CGSize(width: min(short.width, cap), height: short.height)
        case .some(let width) where width == .infinity:
            return CGSize(width: subviews[0].sizeThatFits(.unspecified).width, height: short.height)
        case .some(let width):
            return CGSize(width: max(0, width), height: short.height)
        }
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        guard subviews.count == 2 else { return }
        let origin = CGPoint(x: bounds.minX, y: bounds.midY)
        subviews[0].place(at: origin, anchor: .leading,
                          proposal: ProposedViewSize(width: bounds.width, height: bounds.height))
        subviews[1].place(at: origin, anchor: .leading, proposal: .zero)
    }
}

struct StatusMessageLabel: View {
    enum Form: String {
        /// Title and detail, whole.
        case full
        /// The title whole, then as much of the detail as fits (at least
        /// minimumDetailWidth), cut short at the end.
        case cutDetail
        /// The title alone.
        case title
        /// The short title (or the title), cut short at the end.
        case short
    }

    /// The least of a cut detail worth showing; with less room, the title
    /// goes alone.
    static let minimumDetailWidth: CGFloat = 80

    let message: StatusMessage
    let form: Form
    /// Reports its geometry to a StatusMessageProbe (the self-test); off
    /// for the hidden copy that only measures.
    var measures = true

    var body: some View {
        HStack(spacing: 5) {
            Image(systemName: message.symbol)
                .foregroundStyle(message.symbolStyle)
            Text(form == .short ? message.shortTitle ?? message.title : message.title)
                .foregroundStyle(message.isProminent ? HierarchicalShapeStyle.primary : .secondary)
                .fixedSize(horizontal: form == .cutDetail, vertical: false)
                .layoutPriority(1)
                .modifier(StatusMessageMeasure(part: .title, isOn: measures))
            if let detail = message.detail {
                switch form {
                case .full:
                    Text(detail)
                        .foregroundStyle(.secondary)
                        .modifier(StatusMessageMeasure(part: .detail, isOn: measures))
                case .cutDetail:
                    Text(detail)
                        .foregroundStyle(.secondary)
                        .modifier(StatusMessageMeasure(part: .detail, isOn: measures))
                        .frame(minWidth: 0, idealWidth: Self.minimumDetailWidth, maxWidth: .infinity, alignment: .leading)
                case .title, .short:
                    EmptyView()
                }
            }
        }
        .lineLimit(1)
        .truncationMode(.tail)
        .fixedSize(horizontal: form == .full || form == .title, vertical: false)
        .modifier(StatusMessageMeasure(part: .label, isOn: measures, form: form))
    }
}

/// What the self-test measures of the status bar's message (it sets one in
/// the environment; the app does not): the room the bar gives the message,
/// the label drawn in it and its parts, and which form it took.
@MainActor
final class StatusMessageProbe {
    enum Part { case slot, label, title, detail }

    private(set) var widths: [Part: CGFloat] = [:]
    private(set) var form: StatusMessageLabel.Form?

    func record(_ part: Part, width: CGFloat, form: StatusMessageLabel.Form?) {
        widths[part] = width
        if let form { self.form = form }
    }

    /// Forgets what it measured (a form without a detail draws none).
    func clear() {
        widths = [:]
        form = nil
    }
}

extension EnvironmentValues {
    @Entry var statusMessageProbe: StatusMessageProbe? = nil
}

/// Reports a part's width to the environment's StatusMessageProbe, if any.
struct StatusMessageMeasure: ViewModifier {
    let part: StatusMessageProbe.Part
    var isOn = true
    var form: StatusMessageLabel.Form?
    @Environment(\.statusMessageProbe) private var probe

    func body(content: Content) -> some View {
        if let probe, isOn {
            content.onGeometryChange(for: CGFloat.self) { $0.size.width } action: { width in
                probe.record(part, width: width, form: form)
            }
        } else {
            content
        }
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
        .accessibilityAddTraits(.isStaticText)
        .accessibilityLabel(Text("Floppy drive \(status.drive + 1)"))
        .accessibilityValue(status.name.map { Text($0) } ?? Text("Empty"))
    }
}

/// One lamp for all hard disks (SASI/IDE and SCSI; not the CD-ROM drive);
/// the tooltip lists the attached images. A warning badge on the drive
/// while NP2A cannot open one of them (the list says which).
struct HardDiskItem: View {
    let images: [String]
    var hasWarning = false
    let sampler: StatusBarSampler

    var body: some View {
        HStack(spacing: 3) {
            Image(systemName: images.isEmpty ? "internaldrive" : "internaldrive.fill")
                // Over the drive's corner, so that the item keeps its width.
                .overlay(alignment: .bottomTrailing) {
                    if hasWarning {
                        Image(systemName: "exclamationmark.triangle.fill")
                            .symbolRenderingMode(.palette)
                            .foregroundStyle(.black, .yellow)
                            .font(.system(size: 8, weight: .bold))
                            .offset(x: 3, y: 3)
                    }
                }
            SampledLamp(lamp: .hardDisk, sampler: sampler)
        }
        .foregroundStyle(.secondary)
        .help([String(localized: "Hard disk activity"),
               images.isEmpty ? String(localized: "No hard disk images") : images.joined(separator: "\n")]
            .joined(separator: "\n"))
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isStaticText)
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
        .accessibilityAddTraits(.isStaticText)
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
        .accessibilityAddTraits(.isStaticText)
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
                // Every state's symbol in the same width.
                .frame(width: 20, alignment: .leading)
            if showsRate {
                // The widest rate reserves the room, so that the items do
                // not move when the rate changes (44.1 to 48 kHz).
                ZStack(alignment: .leading) {
                    Text(Self.rateText(88_200)).hidden()
                    Text(status.sampleRate.map(Self.rateText) ?? "–")
                }
                .monospacedDigit()
            }
        }
        .foregroundStyle(.secondary)
        .help(description)
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isStaticText)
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

/// The MIDI boards' synthesizer: its lamp lights while MIDI plays; dimmed
/// while no SoundFont is chosen, with a warning badge while the SoundFont
/// cannot be used. A click opens Settings > Devices, where the SoundFont is
/// chosen.
struct MIDIItem: View {
    let status: MIDIBarStatus
    let sampler: StatusBarSampler
    @Environment(\.openSettings) private var openSettings

    var body: some View {
        Button {
            SettingsRouter.shared.selection = .devices
            openSettings()
        } label: {
            HStack(spacing: 3) {
                Image(systemName: "pianokeys")
                    .opacity(status.state == .none ? 0.45 : 1)
                    // Over the keys' corner, so that the item keeps its width.
                    .overlay(alignment: .bottomTrailing) {
                        if status.state == .problem {
                            Image(systemName: "exclamationmark.triangle.fill")
                                .symbolRenderingMode(.palette)
                                .foregroundStyle(.black, .yellow)
                                .font(.system(size: 8, weight: .bold))
                                .offset(x: 3, y: 3)
                        }
                    }
                SampledLamp(lamp: .midi, sampler: sampler)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .foregroundStyle(.secondary)
        .help(description.joined(separator: "\n"))
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isButton)
        .accessibilityLabel("MIDI")
        .accessibilityValue(Text(description.joined(separator: ", ")))
    }

    /// The state, the SoundFont's title and the problem.
    private var description: [String] {
        switch status.state {
        case .none:
            [String(localized: "No SoundFont chosen: MIDI is silent")]
        case .loaded:
            [String(localized: "MIDI activity"), status.name].compactMap { $0 }
        case .problem:
            [String(localized: "MIDI is silent"), status.problem, status.name].compactMap { $0 }
        }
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
        .accessibilityAddTraits(.isStaticText)
        .accessibilityLabel(Text(name))
        .accessibilityValue(isOn ? Text("On") : Text("Off"))
    }
}

/// SHIFT, CTRL and GRPH latched down (Machine > Keyboard Mode > … Locks
/// When Pressed): the legends of the locked keys.
struct KeyLocksItem: View {
    let locks: KeyboardLocks

    private var legends: [String] {
        [(KeyboardLocks.shift, "SHIFT"), (.ctrl, "CTRL"), (.grph, "GRPH")]
            .filter { locks.contains($0.0) }
            .map(\.1)
    }

    var body: some View {
        let shown = legends.joined(separator: " ")
        HStack(spacing: 3) {
            StatusLamp(isOn: true, color: .green)
            Text(verbatim: shown)
        }
        .help(Text("Locked: \(shown). Press the key again to release it."))
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isStaticText)
        .accessibilityLabel(Text("Locked keys"))
        .accessibilityValue(Text(verbatim: shown))
    }
}

struct MouseItem: View {
    let status: MouseStatus

    var body: some View {
        Image(systemName: status.isCaptured ? "computermouse.fill" : "computermouse")
            .foregroundStyle(status.isCaptured ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
            .help(help)
            .accessibilityAddTraits(.isImage)
            .accessibilityLabel("Mouse Capture")
            .accessibilityValue(status.isCaptured ? Text("On") : Text("Off"))
    }

    private var help: Text {
        if status.isCaptured { return Text("Mouse captured. Press ⇧⌘M to release.") }
        if status.seamless { return Text("Seamless mouse via the NP21/W driver. Press ⇧⌘M for relative movement.") }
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
        case idle, mouseCaptured, notice, warning, longWarning, hardDiskWarning, allLamps, resetPending
        case midiNone, midiPlaying, midiProblem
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
                                                    title: String(localized: "Mouse captured. Press ⇧⌘M to release."),
                                                    shortTitle: String(localized: "⇧⌘M releases the mouse"),
                                                    isProminent: true)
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
        case .warning:
            let failed = StatusMessage(id: "warning", symbol: "exclamationmark.triangle",
                                       title: String(localized: "Could Not Resume"),
                                       detail: String(localized: "The saved state could not be used. The machine started afresh."),
                                       isProminent: true, isWarning: true)
            return StatusBarContent(message: failed, floppies: twoDrives, cd: nil, audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 100, framesPerSecond: 56.4))
        case .longWarning:
            // A resume refused because an image changed (the alert names
            // it): where the line is longer than the room, it is cut short
            // at the end.
            let refused = StatusMessage(id: "longWarning", symbol: "exclamationmark.triangle",
                                        title: String(localized: "Could Not Resume"),
                                        detail: AppModel.imagesChangedStatusLine,
                                        isProminent: true, isWarning: true)
            return StatusBarContent(message: refused, floppies: twoDrives, cd: nil, audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 100, framesPerSecond: 56.4))
        case .hardDiskWarning:
            return StatusBarContent(message: nil, floppies: twoDrives, cd: CDStatus(name: nil),
                                    hardDisks: ["IDE #0: missing.nhd (cannot be opened)"], hardDiskWarning: true,
                                    audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 100, framesPerSecond: 56.4))
        case .resetPending:
            let pending = StatusMessage(id: "resetPending", symbol: "arrow.counterclockwise.circle",
                                        title: String(localized: "Changes take effect when the machine is reset."),
                                        shortTitle: String(localized: "Reset to apply changes"))
            return StatusBarContent(message: pending, floppies: twoDrives, cd: nil, audio: audio, isRunning: true,
                                    mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(speedPercent: 100, framesPerSecond: 56.4))
        case .midiNone, .midiPlaying, .midiProblem:
            let midi = switch scenario {
            case .midiNone: MIDIBarStatus(state: .none)
            case .midiPlaying: MIDIBarStatus(state: .loaded, name: "Neiro Sine")
            default: MIDIBarStatus(state: .problem, name: "Instruments.sf2",
                                   problem: String(localized: "The SoundFont file was moved or deleted. Choose it again where it is now."))
            }
            return StatusBarContent(message: nil, floppies: twoDrives, cd: CDStatus(name: nil), audio: audio, midi: midi,
                                    isRunning: true, mouse: MouseStatus(isCaptured: false, clickToCapture: true),
                                    sampler: StatusBarSampler(midiLamp: scenario == .midiPlaying, speedPercent: 100,
                                                              framesPerSecond: 56.4))
        case .allLamps:
            let four = (0..<4).map { FloppyStatus(drive: $0, name: "Disk \($0 + 1).d88") }
            return StatusBarContent(message: nil, floppies: four, cd: CDStatus(name: "Data.iso"),
                                    audio: AudioStatus(sampleRate: 48_000, isMuted: true, isUnavailable: false),
                                    midi: MIDIBarStatus(state: .loaded, name: "Neiro Sine"),
                                    isRunning: true, mouse: MouseStatus(isCaptured: true, clickToCapture: true),
                                    sampler: StatusBarSampler(floppyLamps: 0b1111, hardDiskLamp: true, cdLamp: true,
                                                              midiLamp: true, speedPercent: 100, framesPerSecond: 56.4,
                                                              capsLock: true, kanaLock: true, keyLocks: [.shift, .grph]))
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

#Preview("Warning") {
    StatusBarPreview(scenario: .warning)
}

#Preview("All Lamps") {
    StatusBarPreview(scenario: .allLamps)
}

#Preview("Long Warning") {
    StatusBarPreview(scenario: .longWarning)
}

#Preview("Actual Size, Long Warning") {
    StatusBarPreview(scenario: .longWarning, width: 640)
}

#Preview("Hard Disk Warning") {
    StatusBarPreview(scenario: .hardDiskWarning)
}

#Preview("Actual Size, Mouse Captured") {
    StatusBarPreview(scenario: .mouseCaptured, width: 640)
}

#Preview("Actual Size, All Lamps") {
    StatusBarPreview(scenario: .allLamps, width: 640)
}

#Preview("Actual Size, Reset Pending") {
    StatusBarPreview(scenario: .resetPending, width: 640)
}

#Preview("Actual Size, Notice") {
    StatusBarPreview(scenario: .notice, width: 640)
}

#Preview("Actual Size, MIDI Without SoundFont") {
    StatusBarPreview(scenario: .midiNone, width: 640)
}

#Preview("MIDI Playing") {
    StatusBarPreview(scenario: .midiPlaying)
}

#Preview("Actual Size, MIDI SoundFont Problem") {
    StatusBarPreview(scenario: .midiProblem, width: 640)
}
