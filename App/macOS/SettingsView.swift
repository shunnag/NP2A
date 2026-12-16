//
// SettingsView.swift: the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

enum SettingsPane: String, Hashable {
    case machine, display, sound, drives, input, files
}

/// Lets menu commands pick the pane the Settings window shows.
@MainActor
@Observable
final class SettingsRouter {
    static let shared = SettingsRouter()
    var selection: SettingsPane = .machine
}

/// Machine settings loaded from the core, edited, and written back.
@MainActor
@Observable
final class MachineSettingsEditor {
    var settings = MachineSettings()
    private(set) var applied = MachineSettings()
    private(set) var isLoaded = false
    var hardDisks: [DiskSlot: String] = [:]

    func load(_ session: EmulatorSession) async {
        guard session.isRunning,
              let values = try? await session.settings(MachineSettings.keys) else { return }
        applied = MachineSettings(values: values)
        settings = applied
        isLoaded = true
        await loadHardDisks(session)
    }

    func loadHardDisks(_ session: EmulatorSession) async {
        var disks: [DiskSlot: String] = [:]
        for slot in Self.slots {
            if let path = try? await session.hardDiskPath(slot) {
                disks[slot] = path
            }
        }
        hardDisks = disks
    }

    static let slots: [DiskSlot] = [.ide(0), .ide(1), .ide(2), .ide(3), .scsi(0), .scsi(1), .scsi(2), .scsi(3)]

    /// Writes changed values to the core and np2a.ini.
    func commit(_ model: AppModel) async {
        let changes = settings.changes(from: applied)
        guard isLoaded, !changes.isEmpty else { return }
        do {
            for change in changes {
                try await model.session.setSetting(change.key, to: change.value)
            }
            try await model.session.saveSettings()
            applied = settings
            model.resetPending = true
        } catch {
            model.show(error)
        }
    }
}

struct SettingsView: View {
    let model: AppModel
    @State private var router = SettingsRouter.shared
    @State private var editor = MachineSettingsEditor()

    var body: some View {
        TabView(selection: $router.selection) {
            Tab("Machine", systemImage: "cpu", value: SettingsPane.machine) {
                MachinePane(model: model, editor: editor)
            }
            Tab("Display", systemImage: "display", value: SettingsPane.display) {
                DisplayPane(model: model, editor: editor)
            }
            Tab("Sound", systemImage: "speaker.wave.2", value: SettingsPane.sound) {
                SoundPane(model: model, editor: editor)
            }
            Tab("Drives", systemImage: "internaldrive", value: SettingsPane.drives) {
                DrivesPane(model: model, editor: editor)
            }
            Tab("Input", systemImage: "keyboard", value: SettingsPane.input) {
                InputPane(model: model)
            }
            Tab("Files", systemImage: "folder", value: SettingsPane.files) {
                FilesPane(model: model)
            }
        }
        .scenePadding()
        .frame(width: 560)
        .task { await editor.load(model.session) }
        .onChange(of: editor.settings) { _, _ in
            Task { await editor.commit(model) }
        }
    }
}

/// "Takes effect after a reset" with a Reset Now button.
struct ResetNotice: View {
    let model: AppModel

    var body: some View {
        HStack {
            Image(systemName: "arrow.counterclockwise.circle")
                .foregroundStyle(.secondary)
            Text("Changes take effect when the machine is reset.")
                .font(.callout)
                .foregroundStyle(.secondary)
            Spacer()
            Button("Reset Now") { model.reset() }
                .disabled(!model.resetPending || !model.session.isRunning)
        }
    }
}

struct MachinePane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        Form {
            Section {
                Picker("Model", selection: $editor.settings.model) {
                    Text("PC-9801VX").tag(PC98Model.vx)
                    Text("PC-9801VM").tag(PC98Model.vm)
                    Text("EPSON PC-286/386").tag(PC98Model.epson)
                }
                Picker("Base clock", selection: $editor.settings.baseClock) {
                    Text("2.4576 MHz").tag(BaseClock.mhz2_5)
                    Text("1.9968 MHz").tag(BaseClock.mhz2_0)
                }
                Picker("Multiplier", selection: $editor.settings.multiplier) {
                    ForEach(multipliers, id: \.self) { value in
                        Text("×\(value)").tag(value)
                    }
                }
                LabeledContent("CPU clock") {
                    Text(editor.settings.cpuMHz.formatted(.number.precision(.fractionLength(2))) + " MHz")
                        .monospacedDigit()
                }
                Picker("Memory", selection: $editor.settings.memoryMB) {
                    ForEach(memoryChoices, id: \.self) { mb in
                        Text(memoryLabel(mb)).tag(mb)
                    }
                }
                Picker("FPU", selection: $editor.settings.fpu) {
                    Text("Berkeley SoftFloat (80-bit)").tag(FPUType.softFloat)
                    Text("DOSBox (64-bit)").tag(FPUType.dosBox)
                    Text("DOSBox with 64-bit integers").tag(FPUType.dosBox2)
                }
            }
            Section {
                ResetNotice(model: model)
            }
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .disabled(!editor.isLoaded)
    }

    private var multipliers: [UInt32] {
        var values = MachineSettings.multiplierChoices
        if !values.contains(editor.settings.multiplier) { values.append(editor.settings.multiplier) }
        return values.sorted()
    }

    private var memoryChoices: [Int] {
        var values = MachineSettings.memoryChoices
        if !values.contains(editor.settings.memoryMB) { values.append(editor.settings.memoryMB) }
        return values.sorted()
    }

    private func memoryLabel(_ mb: Int) -> String {
        // 640 KB of main memory plus the extended memory.
        let total = Double(mb) + 0.6
        return total.formatted(.number.precision(.fractionLength(1))) + " MB"
    }
}

struct DisplayPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Presentation") {
                Picker("Filter", selection: $preferences.filter) {
                    Text("Sharp Bilinear").tag(ScreenFilter.sharpBilinear)
                    Text("Nearest Neighbor").tag(ScreenFilter.nearest)
                    Text("Bilinear").tag(ScreenFilter.linear)
                }
                Picker("Aspect ratio", selection: $preferences.aspect) {
                    Text("Square Pixels (16:10)").tag(AspectMode.squarePixels)
                    Text("4:3 Display").tag(AspectMode.fourByThree)
                }
                Toggle("Use whole-number scaling in full screen", isOn: $preferences.integerScalingInFullScreen)
            }
            Section("Emulated display") {
                Toggle("Skip every other line (scanlines)", isOn: $editor.settings.skipLine)
                LabeledContent("Scanline brightness") {
                    Slider(value: Binding(get: { Double(editor.settings.skipLight) },
                                          set: { editor.settings.skipLight = Int($0) }), in: 0...255)
                }
                .disabled(!editor.settings.skipLine)
                Picker("LCD mode", selection: $editor.settings.lcdMode) {
                    Text("Off").tag(0)
                    Text("LCD").tag(1)
                    Text("LCD, reversed").tag(3)
                }
                ResetNotice(model: model)
            }
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .onChange(of: preferences.filter) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.aspect) { _, _ in model.applyPreferences() }
    }
}

struct SoundPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Output") {
                LabeledContent("Volume") {
                    Slider(value: $preferences.volume, in: 0...1)
                }
                Toggle("Mute", isOn: $preferences.isMuted)
            }
            Section("Sound board") {
                Picker("Board", selection: $editor.settings.soundBoardID) {
                    // Boards this build cannot emulate (the Sound Blaster 16
                    // ones when built with NP2A_SB16=0) are left out; a
                    // setting that names one is shown as such.
                    ForEach(SoundBoard.available) { board in
                        Text(board.name.isEmpty ? String(localized: "None") : board.name).tag(board.id)
                    }
                    let current = editor.settings.soundBoardID
                    if !SoundBoard.available.contains(where: { $0.id == current }) {
                        if let board = SoundBoard.all.first(where: { $0.id == current }) {
                            Text("\(board.name) (not included in this build)").tag(current)
                        } else {
                            Text(String(format: "0x%02X", current)).tag(current)
                        }
                    }
                }
                volume("FM", \.fmVolume)
                volume("SSG", \.ssgVolume)
                volume("ADPCM", \.adpcmVolume)
                volume("PCM", \.pcmVolume)
                volume("Rhythm", \.rhythmVolume)
                Picker("Beep", selection: $editor.settings.beepVolume) {
                    Text("Off").tag(0)
                    Text("Low").tag(1)
                    Text("Medium").tag(2)
                    Text("High").tag(3)
                }
                if editor.settings.useFMGen != nil {
                    Toggle("Use fmgen for FM sound", isOn: Binding(get: { editor.settings.useFMGen ?? false },
                                                                   set: { editor.settings.useFMGen = $0 }))
                }
            }
            Section("Mixing") {
                Picker("Sample rate", selection: $editor.settings.sampleRate) {
                    ForEach(MachineSettings.sampleRateChoices, id: \.self) { rate in
                        Text("\(rate) Hz").tag(rate)
                    }
                }
                Stepper(value: $editor.settings.bufferMilliseconds, in: 20...1000, step: 10) {
                    LabeledContent("Core buffer", value: "\(editor.settings.bufferMilliseconds) ms")
                }
                Text("MIDI output is not available yet.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                ResetNotice(model: model)
            }
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .disabled(!editor.isLoaded)
        .onChange(of: preferences.volume) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.isMuted) { _, _ in model.applyPreferences() }
    }

    private func volume(_ title: LocalizedStringKey, _ keyPath: WritableKeyPath<MachineSettings, Int>) -> some View {
        LabeledContent(title) {
            Slider(value: Binding(get: { Double(editor.settings[keyPath: keyPath]) },
                                  set: { editor.settings[keyPath: keyPath] = Int($0) }), in: 0...128)
        }
    }
}

struct DrivesPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section {
                ForEach(0..<4, id: \.self) { unit in
                    Picker(DiskSlotName.name(.ide(unit)), selection: $editor.settings.ideTypes[unit]) {
                        Text("None").tag(IDEDeviceType.none)
                        Text("Hard Disk").tag(IDEDeviceType.hardDisk)
                        Text("CD-ROM").tag(IDEDeviceType.cdrom)
                    }
                    if editor.settings.ideTypes[unit] == .hardDisk {
                        HStack {
                            imageControls(.ide(unit))
                        }
                        .padding(.leading, 16)
                    }
                }
            } header: {
                Text("IDE")
            } footer: {
                Text("By default IDE 2 is the CD-ROM drive, as in NP2kai.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section("SCSI") {
                ForEach(0..<4, id: \.self) { unit in
                    HStack {
                        Text(DiskSlotName.name(.scsi(unit)))
                            .frame(width: 80, alignment: .leading)
                        imageControls(.scsi(unit))
                    }
                }
            }
            Section("CD-ROM") {
                LabeledContent("Drive") {
                    Text(model.session.cdDrive.map { DiskSlotName.name(.ide($0)) } ?? String(localized: "None"))
                }
                LabeledContent("Disc") {
                    Text(model.session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent } ?? String(localized: "None"))
                        .lineLimit(1)
                        .truncationMode(.middle)
                }
                HStack {
                    Button("Insert…") { model.chooseCD() }
                    Button("Eject") { model.insertCD(nil) }
                        .disabled(model.session.cdPath == nil)
                }
                .disabled(model.session.cdDrive == nil)
            }
            Section {
                Button("Create New Disk Image…") { model.showNewDisk = true }
                Toggle("Insert floppy disks again at launch", isOn: $preferences.remountFloppies)
                ResetNotice(model: model)
            }
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .disabled(!editor.isLoaded)
        .onChange(of: model.resetPending) { _, _ in
            Task { await editor.loadHardDisks(model.session) }
        }
    }

    @ViewBuilder
    private func imageControls(_ slot: DiskSlot) -> some View {
        let path = editor.hardDisks[slot] ?? ""
        Text(path.isEmpty ? String(localized: "No image") : URL(fileURLWithPath: path).lastPathComponent)
            .lineLimit(1)
            .truncationMode(.middle)
            .foregroundStyle(path.isEmpty ? .secondary : .primary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .help(path)
        Button("Choose…") {
            model.chooseHardDisk(slot: slot)
            Task {
                try? await Task.sleep(for: .milliseconds(300))
                await editor.loadHardDisks(model.session)
            }
        }
        Button {
            model.attachHardDisk(nil, slot: slot)
            Task {
                try? await Task.sleep(for: .milliseconds(300))
                await editor.loadHardDisks(model.session)
            }
        } label: {
            Image(systemName: "minus.circle")
        }
        .buttonStyle(.borderless)
        .disabled(path.isEmpty)
        .accessibilityLabel("Remove image")
    }
}

struct InputPane: View {
    let model: AppModel

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Keyboard") {
                Picker("Keyboard layout", selection: $preferences.keyboardLayout) {
                    Text("Automatic (\(layoutName(MacKeyboardLayout.current())))").tag(LayoutPreference.automatic)
                    Text("Japanese (JIS)").tag(LayoutPreference.jis)
                    Text("US (ANSI)").tag(LayoutPreference.ansi)
                    Text("International (ISO)").tag(LayoutPreference.iso)
                }
                Picker("NFER and XFER keys", selection: $preferences.conversionKeys) {
                    Text("英数 and かな only").tag(ConversionKeyMapping.none)
                    Text("Left and right Command").tag(ConversionKeyMapping.commandKeys)
                }
                Text("Option is GRPH. F11–F15 are vf1–vf5. Use Machine > Send Key for keys your keyboard lacks.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section("Mouse") {
                LabeledContent("Speed") {
                    Slider(value: $preferences.mouseSpeed, in: 0.25...4)
                }
                Toggle("Click the screen to capture the mouse", isOn: $preferences.clickToCapture)
            }
            Section("Game controller") {
                Picker("Controller", selection: $preferences.gamepadMode) {
                    Text("Off").tag(GamepadMode.off)
                    Text("Joystick port").tag(GamepadMode.joystick)
                    Text("Keyboard keys").tag(GamepadMode.keys)
                }
                LabeledContent("Connected") {
                    Text(model.gamepad.controllerName ?? String(localized: "None"))
                }
            }
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .onChange(of: preferences.keyboardLayout) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.conversionKeys) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.mouseSpeed) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.clickToCapture) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.gamepadMode) { _, _ in model.applyPreferences() }
    }

    private func layoutName(_ layout: KeyboardLayoutType) -> String {
        switch layout {
        case .jis: String(localized: "JIS")
        case .ansi: String(localized: "ANSI")
        case .iso: String(localized: "ISO")
        }
    }
}

struct FilesPane: View {
    let model: AppModel
    @State private var status: [EmulatorLibrary.ROMFile] = []

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section {
                LabeledContent("ROM folder") {
                    Text(model.library.romsDirectory.path(percentEncoded: false))
                        .lineLimit(2)
                        .truncationMode(.middle)
                        .textSelection(.enabled)
                }
                HStack {
                    Button("Show in Finder") {
                        try? model.library.prepare()
                        NSWorkspace.shared.activateFileViewerSelecting([model.library.romsDirectory])
                    }
                    Button("Check Again") { refresh() }
                }
                Text("Copy the ROM files of your own PC-98 here. NP2A includes no ROM files and never downloads them. Without bios.rom and font.rom, NP2A uses its built-in BIOS and fonts made from macOS fonts.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section("Files") {
                ForEach(status) { rom in
                    LabeledContent(rom.name) {
                        if rom.isPresent {
                            Label("Found", systemImage: "checkmark.circle.fill")
                                .foregroundStyle(.green)
                        } else {
                            Label(rom.role == .recommended ? "Missing (recommended)" : "Missing (optional)",
                                  systemImage: rom.role == .recommended ? "exclamationmark.circle" : "circle.dashed")
                                .foregroundStyle(.secondary)
                        }
                    }
                }
            }
            Section("Behaviour") {
                Toggle("Pause when the window is minimised", isOn: $preferences.pauseWhenMinimized)
                Toggle("Pause when NP2A is in the background", isOn: $preferences.pauseWhenInactive)
            }
        }
        .formStyle(.grouped)
        .modifier(SettingsPaneHeight())
        .onAppear(perform: refresh)
    }

    private func refresh() {
        status = model.library.romStatus()
    }
}

/// Names of hard disk slots for people. IDE units are numbered from 1, like
/// the drives FDD1...FDD4 and the np2a.ini keys IDE1TYPE...IDE4TYPE and
/// HDD1FILE...HDD4FILE, with their place on the two IDE channels; SCSI IDs
/// are numbered from 0, like SCSIHDD0...SCSIHDD3 and SCSI itself.
enum DiskSlotName {
    static func name(_ slot: DiskSlot) -> String {
        switch slot {
        case .ide(0): String(localized: "IDE 1 (Primary Master)")
        case .ide(1): String(localized: "IDE 2 (Primary Slave)")
        case .ide(2): String(localized: "IDE 3 (Secondary Master)")
        case .ide(let unit): String(localized: "IDE \(unit + 1) (Secondary Slave)")
        case .scsi(let id): String(localized: "SCSI ID \(id)")
        }
    }
}

/// Sizes a settings pane (a grouped Form, which scrolls) to the height of
/// its content, so that the Settings window fits each pane as it switches
/// panes; only a pane taller than maxHeight scrolls.
struct SettingsPaneHeight: ViewModifier {
    @State private var contentHeight: CGFloat?

    func body(content: Content) -> some View {
        content
            .onScrollGeometryChange(for: CGFloat.self) { geometry in
                geometry.contentSize.height + geometry.contentInsets.top + geometry.contentInsets.bottom
            } action: { _, height in
                contentHeight = height
            }
            .frame(height: min(contentHeight ?? 360, Self.maxHeight))
    }

    /// The visible height of the screen less room for the title bar, the
    /// tab bar and the window margins, at most 720 points.
    @MainActor static var maxHeight: CGFloat {
        let screen = NSScreen.main?.visibleFrame.height ?? 800
        return max(320, min(720, screen - 160))
    }
}
