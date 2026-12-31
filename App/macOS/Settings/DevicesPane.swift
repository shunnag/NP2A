//
// DevicesPane.swift: the Devices pane of the Settings window and its
// PC-9861K sheet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// MIDI boards and the synthesizer they play through, serial ports, the
/// printer, the network and the shared folder (NP2kai for Windows: the MIDI
/// option, Serial option and Host drive dialogs). The boards the guest sees
/// can be set up; the host side of the serial ports, the printer, the network
/// and MIDI input is not in this build yet and is shown disabled.
struct DevicesPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showPC9861K = false

    var body: some View {
        Form {
            synthesizer
            Section("MIDI boards", scope: .machine(editor.kind)) {
                let mpu = editor.settings[bool: "USEMPU98"]
                let smpu = editor.settings[bool: "USE_SMPU"]
                Toggle("MPU-PC98II", isOn: editor.bool("USEMPU98"))
                Group {
                    mpuSwitches("optMPU98")
                    midiOutputPicker
                    modulePicker("MIDI module", key: "mpu98mod")
                }
                .dependentRow(on: "MPU-PC98II", isOn: mpu)
                Toggle("S-MPU (Roland MPU-401 compatible)", isOn: editor.bool("USE_SMPU"))
                Group {
                    mpuSwitches("opt_SMPU")
                    midiOutputPicker
                    modulePicker("Port A module", key: "smpuAmod")
                    modulePicker("Port B module", key: "smpuBmod")
                }
                .dependentRow(on: "S-MPU (Roland MPU-401 compatible)", isOn: smpu)
                muteBToggle
                    .dependentRow(on: "S-MPU (Roland MPU-401 compatible)", isOn: smpu)
                BoardResourceNotesView(notes: BoardResources.notes(editor.settings.values),
                                       boards: [.mpuPC98II, .sMPU])
            }
            .disabled(!editor.isLoaded)
            Section("Serial ports", scope: .machine(editor.kind)) {
                Toggle("PC-9861K serial board", isOn: editor.bool("pc9861_e"))
                Button("PC-9861K Switches…") { showPC9861K = true }
                    .dependentRow(on: "PC-9861K serial board", isOn: editor.settings[bool: "pc9861_e"])
            }
            .disabled(!editor.isLoaded)
            Section {
                Group {
                    hostPicker("COM1 (built-in)")
                    hostPicker("COM2 (PC-9861K channel 1)")
                    hostPicker("COM3 (PC-9861K channel 2)")
                }
                .unsupportedRow()
                UnsupportedNote(text: "Connecting serial ports to the Mac is not supported in this build.")
            }
            Section {
                Group {
                    hostPicker("Printer")
                    hostPicker("Network (LGY-98)")
                }
                .unsupportedRow()
                UnsupportedNote()
            }
            sharedFolder
                .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) { footer }
        .modifier(SettingsPaneHeight())
        .sheet(isPresented: $showPC9861K) {
            PC9861KSheet(editor: editor)
        }
    }

    var footer: SettingsPaneFooter {
        SettingsPaneFooter(pane: .devices, model: model, editor: editor,
                           resetMessage: model.midiBoardResetPending
                            ? "Reset the machine to apply the MIDI board settings."
                            : "Some changes take effect when the machine is reset.")
    }

    /// Whether a SoundFont is chosen, as the core sees it (sf2_file).
    private var hasSoundFont: Bool { !editor.settings[text: "sf2_file"].isEmpty }

    /// S-MPU's "Mute port B": NP2A plays each port through its own
    /// synthesizer, so while a SoundFont is chosen port B is always muted
    /// in MPU-401 mode (np2a_midi.c; the setting itself is kept).
    @ViewBuilder
    private var muteBToggle: some View {
        if hasSoundFont {
            Toggle("Mute port B in MPU-401 mode", isOn: .constant(true))
                .unavailableRow(true, help: Text("Each S-MPU port has its own synthesizer, so port B never repeats port A."))
        } else {
            Toggle("Mute port B in MPU-401 mode", isOn: editor.bool("SMPUMUTB"))
        }
    }

    /// Where a MIDI board's port plays: the built-in synthesizer, the only
    /// output this build has.
    private var midiOutputPicker: some View {
        Picker("MIDI output", selection: .constant(0)) {
            Text("Built-in synthesizer").tag(0)
            Text("External MIDI device (not included in this build)").tag(1)
                .selectionDisabled()
        }
    }

    /// The MIDI module a port's synthesizer starts as: how it reads program
    /// and bank numbers until the music chooses a mode itself (NeiroKit's
    /// profile, np2a.ini 0...10).
    @ViewBuilder
    private func modulePicker(_ title: LocalizedStringKey, key: String) -> some View {
        if editor.catalog.has(key) {
            Picker(title, selection: editor.number(key)) {
                ForEach(Self.modules, id: \.value) { module in
                    Text(module.name).tag(module.value)
                }
            }
            .settingsHelp(moduleHelp(editor.settings[number: key]))
        } else {
            Picker(title, selection: .constant(0)) {
                Text("Automatic").tag(0)
            }
            .unavailableRow(true, help: Text("This build has no MIDI synthesizer."))
        }
    }

    private func moduleHelp(_ value: Int) -> Text {
        switch value {
        case 10:
            Text("GM2 uses the SoundFont’s instrument variations and drum kits. Automatic also recognises GM2 System On.")
        case 8, 9:
            Text("XGlite maps 339 voices. XGlite Extended maps 458. The instruments you hear depend on the SoundFont.")
        default:
            Text("Music written for the MT-32 or CM-64 needs the module “MT-32 / CM-64”. It plays the SoundFont’s instruments in their place: sounds that a program sends to the module itself are not heard.")
        }
    }

    /// The modules, as np2a.ini numbers them (NeiroKit's profiles).
    private static let modules: [(value: Int, name: LocalizedStringResource)] = [
        (0, "Automatic"), (1, "GM"), (2, "SC-55"), (3, "SC-55 map (GS)"), (4, "SC-88"), (5, "SC-88Pro"),
        (6, "XG"), (7, "MT-32 / CM-64"), (8, "XGlite"), (9, "XGlite Extended"),
        (10, "GM2 (tone selection)"),
    ]

    /// The SoundFont the MIDI boards play through (one for both machine
    /// types), what is wrong with it, and what NP2A cannot do yet.
    var synthesizer: some View {
        let midi = model.midiDisplay
        let boardOn = editor.settings[bool: "USEMPU98"] || editor.settings[bool: "USE_SMPU"]
        return Section("MIDI synthesizer", scope: .shared) {
            SoundFontRows(model: model, midi: midi)
                .unavailableRow(!model.hasMIDI || !editor.isLoaded || model.isSwitchingMachineType,
                                help: Text(model.hasMIDI ? "The machine is not running." : "This build has no MIDI synthesizer."))
            if !model.hasMIDI {
                UnsupportedNote(text: "This build has no MIDI synthesizer.")
            } else {
                if let problem = model.soundFontProblem ?? midi.problem {
                    Label(problem, systemImage: "exclamationmark.triangle")
                        .foregroundStyle(.secondary)
                } else if let hint = model.midiRecognitionHint {
                    HStack(alignment: .firstTextBaseline) {
                        Label(hint, systemImage: "info.circle")
                            .fixedSize(horizontal: false, vertical: true)
                        Spacer()
                        Button("Dismiss tip", systemImage: "xmark.circle") { model.midiConnectionStart = nil }
                            .buttonStyle(.borderless)
                            .labelStyle(.iconOnly)
                            .settingsHelp(Text("Dismiss tip"))
                    }
                    .font(.callout)
                    .foregroundStyle(.secondary)
                } else if midi.state == .none && boardOn && model.soundFontProgress == nil {
                    Label("Download or choose a SoundFont to hear MIDI.", systemImage: "info.circle")
                        .settingsHelp(Text("MIDI boards respond to programs only when a SoundFont is selected."))
                        .foregroundStyle(.secondary)
                }
            }
            Picker("MIDI input", selection: .constant(0)) {
                Text("None").tag(0)
            }
            .unsupportedRow()
            UnsupportedNote(text: "MIDI input and external MIDI devices are not supported in this build.")
        }
    }

    /// The folder the guest's Hostdrv driver (HOSTDRV.COM) reaches, and
    /// what the guest may do in it (NP2kai for Windows: the Host drive
    /// dialog).
    private var sharedFolder: some View {
        let root = editor.settings[text: "hdrvroot"]
        let sharing = editor.settings[bool: "use_hdrv"]
        let nt = editor.has("usehdrvn") && editor.settings[bool: "usehdrvn"]
        let readOnly = editor.settings[number: "hdrv_acc"] == 1
        return Section("Mac folder sharing", scope: .machine(editor.kind)) {
            Toggle("Share a Mac folder with the PC-98 (Hostdrv)", isOn: editor.bool("use_hdrv"))
                .settingsHelp(Text("The folder and access permissions are set separately for each mode."))
            LabeledContent("Folder") {
                HStack {
                    Text(root.isEmpty ? String(localized: "None") : root)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .help(root)
                    Button("Choose…") { model.chooseSharedFolder(from: SettingsWindowLayout.shared.window) }
                }
            }
            Group {
                Toggle("The PC-98 can read", isOn: editor.bit("hdrv_acc", 1))
                Toggle("The PC-98 can write", isOn: editor.bit("hdrv_acc", 2))
                Toggle("The PC-98 can delete", isOn: editor.bit("hdrv_acc", 4))
            }
            .disabled(nt && readOnly)
            .dependentRow(on: "Share a Mac folder with the PC-98 (Hostdrv)", isOn: sharing)
            if editor.has("usehdrvn") {
                Toggle("Windows 2000 drive (read-only)", isOn: editor.bool("usehdrvn"))
                    .disabled(!nt && (!sharing || !readOnly))
                    .settingsHelp(Text("Allow reading only, then install HOSTDRV.INF from HSTDRVNT.HDM in Windows 2000."))
            }
            if sharing && root.isEmpty {
                // On by default (as in NP2kai), with no folder: nothing is
                // shared (hostdrv_mount() needs a folder), so no warning.
                Label("Nothing is shared until you choose a folder.", systemImage: "info.circle")
                    .foregroundStyle(.secondary)
            } else if sharing && model.sharedFolderAccess == nil {
                Label("NP2A cannot open this folder. Choose it again.", systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.secondary)
            }
        } footer: {
            Group {
                if nt {
                    Text("Allow reading only, then install HOSTDRV.INF from HSTDRVNT.HDM in Windows 2000.")
                } else {
                    Text("With the Hostdrv driver (HOSTDRV.COM) running on the PC-98, the folder is a drive there.")
                }
            }
            .font(.callout)
            .foregroundStyle(.secondary)
        }
    }

    /// A host connection NP2A cannot make yet.
    private func hostPicker(_ title: LocalizedStringKey) -> some View {
        Picker(title, selection: .constant(0)) {
            Text("None").tag(0)
        }
    }

    /// The I/O port and interrupt DIP switches of an MPU-401 board.
    @ViewBuilder
    private func mpuSwitches(_ key: String) -> some View {
        let switches = Binding<MPUSwitches>(get: { MPUSwitches(UInt8(clamping: editor.settings[number: key])) },
                                            set: { editor.settings[number: key] = Int($0.byte) })
        HStack {
            Picker("I/O port", selection: switches.ioPort) {
                ForEach(MPUSwitches.ioPorts, id: \.self) { Text(hexLabel(Int($0))).tag($0) }
            }
            Picker("Interrupt", selection: switches.interrupt) {
                Text("INT0").tag(MPUSwitches.Interrupt.int0)
                Text("INT1").tag(MPUSwitches.Interrupt.int1)
                Text("INT2").tag(MPUSwitches.Interrupt.int2)
                Text("INT5").tag(MPUSwitches.Interrupt.int5)
            }
        }
    }
}

/// The DIP switches of the PC-9861K (NP2kai for Windows: the PC-9861K page
/// of the Serial option dialog, windows/dialog/d_serial.cpp).
struct PC9861KSheet: View {
    @Bindable var editor: MachineSettingsEditor

    static let keys = ["pc9861_s"]

    private var switches: Binding<PC9861KSwitches> {
        Binding(get: { PC9861KSwitches(editor.settings[bytes: "pc9861_s"]) },
                set: { editor.settings[bytes: "pc9861_s"] = $0.bytes })
    }

    var body: some View {
        SettingsSheet(title: "PC-9861K Switches", restoreTitle: "Restore Switch Defaults",
                      keys: Self.keys, editor: editor) {
            ForEach([1, 2], id: \.self) { channel in
                Section(channel == 1 ? "Channel 1 (COM2)" : "Channel 2 (COM3)") {
                    Picker("Mode", selection: mode(channel)) {
                        Text("Synchronous").tag(PC9861KSwitches.Mode.synchronous)
                        Text("Asynchronous").tag(PC9861KSwitches.Mode.asynchronous)
                        Text("Asynchronous, ×16 clock").tag(PC9861KSwitches.Mode.asynchronous16x)
                        Text("Asynchronous, ×64 clock").tag(PC9861KSwitches.Mode.asynchronous64x)
                    }
                    Picker("Speed", selection: speed(channel)) {
                        ForEach(PC9861KSwitches.speeds.indices, id: \.self) { index in
                            Text("\(PC9861KSwitches.speeds[index]) bps").tag(index)
                                // The asynchronous modes cannot have the
                                // lowest speed (SerialOpt61Page::GetMode).
                                .selectionDisabled(index == 0 && switches.wrappedValue.mode(channel: channel).rawValue & 2 == 0)
                        }
                    }
                    if channel == 1 {
                        Picker("Interrupt", selection: switches.channel1Interrupt) {
                            Text("INT0").tag(PC9861KSwitches.Channel1Interrupt.int0)
                            Text("INT1").tag(PC9861KSwitches.Channel1Interrupt.int1)
                            Text("INT2").tag(PC9861KSwitches.Channel1Interrupt.int2)
                            Text("INT3").tag(PC9861KSwitches.Channel1Interrupt.int3)
                        }
                    } else {
                        Picker("Interrupt", selection: switches.channel2Interrupt) {
                            Text("INT0").tag(PC9861KSwitches.Channel2Interrupt.int0)
                            Text("INT4").tag(PC9861KSwitches.Channel2Interrupt.int4)
                            Text("INT5").tag(PC9861KSwitches.Channel2Interrupt.int5)
                            Text("INT6").tag(PC9861KSwitches.Channel2Interrupt.int6)
                        }
                    }
                }
            }
            Section {
                EmptyView()
            } footer: {
                Text("Changes take effect when the machine is reset.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }

    private func mode(_ channel: Int) -> Binding<PC9861KSwitches.Mode> {
        Binding(get: { switches.wrappedValue.mode(channel: channel) },
                set: { mode in
                    var s = switches.wrappedValue
                    s.set(channel: channel, speedIndex: s.speedIndex(channel: channel), mode: mode)
                    switches.wrappedValue = s
                })
    }

    private func speed(_ channel: Int) -> Binding<Int> {
        Binding(get: { switches.wrappedValue.speedIndex(channel: channel) },
                set: { index in
                    var s = switches.wrappedValue
                    s.set(channel: channel, speedIndex: index, mode: s.mode(channel: channel))
                    switches.wrappedValue = s
                })
    }
}
