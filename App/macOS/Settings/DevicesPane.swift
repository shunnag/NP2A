//
// DevicesPane.swift: the Devices pane of the Settings window and its
// PC-9861K sheet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// MIDI boards, serial ports, the printer, the network and the shared
/// folder (NP2kai for Windows: the MIDI option, Serial option and Host drive
/// dialogs). The boards the guest sees can be set up; their host side is not
/// in this build yet and is shown disabled.
struct DevicesPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showPC9861K = false

    var body: some View {
        Form {
            Section("MIDI boards") {
                Toggle("MPU-PC98II", isOn: editor.bool("USEMPU98"))
                mpuSwitches("optMPU98")
                    .disabled(!editor.settings[bool: "USEMPU98"])
                Toggle("S-MPU (Roland MPU-401 compatible)", isOn: editor.bool("USE_SMPU"))
                mpuSwitches("opt_SMPU")
                    .disabled(!editor.settings[bool: "USE_SMPU"])
                Toggle("Mute port B in MPU-401 mode", isOn: editor.bool("SMPUMUTB"))
                    .disabled(!editor.settings[bool: "USE_SMPU"])
                    .dependentRow()
                BoardResourceNotesView(notes: BoardResources.notes(editor.settings.values),
                                       boards: [.mpuPC98II, .sMPU])
            }
            .disabled(!editor.isLoaded)
            Section {
                hostPicker("MIDI output")
                hostPicker("MIDI input")
                hostPicker("MIDI module")
                LabeledContent("MIDI volume") {
                    Slider(value: .constant(128), in: 0...128)
                }
                UnsupportedNote(text: "MIDI output and input are not supported in this build.")
            }
            .disabled(true)
            Section("Serial ports") {
                Toggle("PC-9861K serial board", isOn: editor.bool("pc9861_e"))
                Button("PC-9861K Switches…") { showPC9861K = true }
                    .disabled(!editor.settings[bool: "pc9861_e"])
                    .dependentRow()
            }
            .disabled(!editor.isLoaded)
            Section {
                hostPicker("COM1 (built-in)")
                hostPicker("COM2 (PC-9861K channel 1)")
                hostPicker("COM3 (PC-9861K channel 2)")
                UnsupportedNote(text: "Connecting serial ports to the Mac is not supported in this build.")
            }
            .disabled(true)
            Section {
                hostPicker("Printer")
                hostPicker("Network (LGY-98)")
                UnsupportedNote()
            }
            .disabled(true)
            sharedFolder
                .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .devices, model: model, editor: editor,
                               resetMessage: "Changes take effect when the machine is reset.")
        }
        .modifier(SettingsPaneHeight())
        .sheet(isPresented: $showPC9861K) {
            PC9861KSheet(editor: editor)
        }
    }

    /// The folder the guest's Hostdrv driver (HOSTDRV.COM) reaches, and
    /// what the guest may do in it (NP2kai for Windows: the Host drive
    /// dialog).
    private var sharedFolder: some View {
        let root = editor.settings[text: "hdrvroot"]
        let sharing = editor.settings[bool: "use_hdrv"]
        return Section {
            Toggle("Share a Mac folder with the PC-98 (Hostdrv)", isOn: editor.bool("use_hdrv"))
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
            .disabled(!sharing)
            .dependentRow()
            if sharing && root.isEmpty {
                Label("Choose the folder to share.", systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.secondary)
            } else if sharing && model.sharedFolderAccess == nil {
                Label("NP2A cannot open this folder. Choose it again.", systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.secondary)
            }
        } header: {
            Text("Shared folder")
        } footer: {
            Text("The PC-98 reaches the folder as a drive through the Hostdrv driver (HOSTDRV.COM), which runs in it.")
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
        .dependentRow()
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
