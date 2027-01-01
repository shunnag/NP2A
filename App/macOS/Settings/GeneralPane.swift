//
// GeneralPane.swift: the General pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

/// What NP2A does in the background, the ROM folder and the font file
/// (NP2kai for Windows: the Configure dialog's confirm and resume boxes, the
/// background sound switch, Emulate > Font).
struct GeneralPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var status: [EmulatorLibrary.ROMFile] = []

    private var loads: ROMLoadStatus? {
        guard model.session.isRunning, model.session.kind == editor.kind else { return nil }
        return model.session.romLoadStatus
    }

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Behavior", scope: .shared) {
                Toggle("Pause when the window is minimized", isOn: $preferences.pauseWhenMinimized)
                Toggle("Pause when NP2A is in the background", isOn: $preferences.pauseWhenInactive)
                Toggle("Mute when NP2A is in the background", isOn: $preferences.muteWhenInactive)
                Toggle("Ask before resetting the machine", isOn: $preferences.confirmReset)
                Toggle("Resume the machine where it stopped", isOn: $preferences.resume)
                    .settingsHelp(Text("On quit, NP2A saves the current machine for the next launch. Each mode has its own state and needs the same disk images. Switching modes does not save the state."))
            }
            #if NP2A_SPARKLE
            if let updates = model.updates {
                UpdateSettings(updates: updates)
            }
            #endif
            Section("ROM files", scope: .shared) {
                LabeledContent("ROM folder") {
                    let path = model.library.romsDirectory.path(percentEncoded: false)
                    // One line, shortened in the middle, beside the label
                    // (a small ideal width keeps the row from stacking).
                    Text(path)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .frame(minWidth: 120, idealWidth: 120, maxWidth: .infinity, alignment: .trailing)
                        .textSelection(.enabled)
                        .help(path)
                }
                HStack {
                    Button("Show in Finder") { model.showROMFolder() }
                        .settingsHelp(Text("Copy files from your own PC-98 here. NP2A does not include or download ROM images."))
                    Button("Check Again") { refresh() }
                }
                DisclosureGroup("YM2608 rhythm samples") {
                    ForEach(status.filter { $0.setting == nil }) { file in
                        LabeledContent(file.name) {
                            presence(file.isPresent)
                        }
                    }
                }
            }
            Section("Use external ROMs", scope: .machine(editor.kind)) {
                if loads?.restored == true {
                    Label("Restored a saved state. Reset to check which ROMs are loaded.",
                          systemImage: "clock.arrow.circlepath")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                rom("USE_BIOS", "System BIOS", "Needed for N88-BASIC and some software that checks the BIOS.")
                if editor.catalog.has("rs_cpus"), editor.settings[number: "rs_cpus"] > 1 {
                    Text("For multiple CPUs, keep System BIOS off. RS needs the built-in BIOS to start the other CPUs. You can use font.rom with either BIOS.")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
                rom("IDE_BIOS", "IDE BIOS", "Model-specific. The built-in IDE BIOS is recommended.")
                    .dependentRow(on: "System BIOS", isOn: !editor.catalog.ideTypeKeys.isEmpty
                                  ? editor.settings[bool: "USE_BIOS"] : true)
                rom("SND_ROM", "Sound BIOS", "Uses the file for the selected sound board first, then sound.rom.")
                rom("SCSI_ROM", "SCSI BIOS", "Used when the SCSI interface is active.")
                rom("GPIB_ROM", "GP-IB BIOS", "The GP-IB memory switch must also be on.")
                rom("PCI_ROM", "PCI BIOS", "Requires the PCI bus in Machine. BIOS32 is a separate setting.")
                Text("ITF is built in. The start-up test can be changed in Machine.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            } footer: {
                Text("File indicators show what is in the shared folder. Each machine uses the selected images at reset, when the corresponding hardware is active.")
            }
            .disabled(!editor.isLoaded)
            Section("Font", scope: .machine(editor.kind)) {
                rom("FONT_ROM", "Font ROM or selected font file", "Missing characters use NP2A Dot 16. Turn this off to ignore external font files without forgetting your selection.")
                LabeledContent("Selected file") {
                    let path = editor.settings[text: "fontfile"]
                    Text(path.isEmpty ? String(localized: "ROM folder")
                                      : URL(fileURLWithPath: path).lastPathComponent)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .help(path)
                }
                HStack {
                    Button("Choose…") { model.chooseFontFile(from: SettingsWindowLayout.shared.window) }
                    Button("Use the ROM Folder") { model.useROMFolderFont() }
                        .disabled(editor.settings[text: "fontfile"].isEmpty)
                }
            }
            .settingsHelp(Text("A font ROM of the PC-98, or a font file of another computer NP2kai reads (such as a bitmap). Takes effect when the machine is reset."))
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .general, model: model, editor: editor,
                               resetMessage: "ROM and font changes take effect at reset.",
                               restoreMessage: "Reset to use the default ROM settings and the font in the ROM folder, if present.")
        }
        .modifier(SettingsPaneHeight())
        .onAppear(perform: refresh)
        .onChange(of: preferences.muteWhenInactive) { _, _ in model.applyPreferences() }
    }

    @ViewBuilder
    private func presence(_ found: Bool) -> some View {
        if found {
            Label("Found", systemImage: "checkmark.circle.fill")
                .foregroundStyle(.green)
        } else {
            Label("Missing (optional)", systemImage: "circle.dashed")
                .foregroundStyle(.secondary)
        }
    }

    @ViewBuilder
    private func rom(_ key: String, _ title: LocalizedStringResource, _ detail: LocalizedStringResource) -> some View {
        if editor.catalog.availability(of: key) == .live {
            let candidates = status.filter { $0.setting == key }
            let found = candidates.filter { $0.isPresent && !$0.isTooSmall }.map(\.name)
            let short = candidates.filter(\.isTooSmall)
            let conflicts = candidates.filter(\.hasNameConflict)
            let names = candidates.map(\.name).joined(separator: ", ")
            Toggle(isOn: editor.bool(key)) {
                VStack(alignment: .leading, spacing: 3) {
                    HStack(alignment: .firstTextBaseline, spacing: 8) {
                        Text(title)
                        if let loads, !loads.restored {
                            if loads.loadedSettings.contains(key) {
                                Label("Loaded at reset", systemImage: "memorychip")
                                    .font(.caption)
                                    .foregroundStyle(.tint)
                            } else if !found.isEmpty || !short.isEmpty || !conflicts.isEmpty ||
                                      (key == "FONT_ROM" && !editor.settings[text: "fontfile"].isEmpty) {
                                Text("Not loaded at reset")
                                    .font(.caption)
                                    .foregroundStyle(.secondary)
                            }
                        }
                    }
                    Text(detail).font(.callout).foregroundStyle(.secondary)
                    if !found.isEmpty || (short.isEmpty && conflicts.isEmpty) {
                        HStack(spacing: 6) {
                            presence(!found.isEmpty)
                            Text(verbatim: found.isEmpty ? names : found.joined(separator: ", "))
                                .foregroundStyle(.secondary)
                                .lineLimit(1)
                                .truncationMode(.middle)
                        }
                        .font(.caption)
                        .settingsHelp(Text(verbatim: names))
                    }
                    ForEach(conflicts) { file in
                        Label("Several names differ only in case. Rename your preferred file to \(file.name).",
                              systemImage: "exclamationmark.triangle")
                            .font(.caption)
                            .foregroundStyle(.orange)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    ForEach(short) { file in
                        if let count = file.byteCount, let minimum = file.minimumByteCount {
                            Label("\(file.name) is too small (\(count) bytes, minimum \(minimum)).",
                                  systemImage: "exclamationmark.triangle")
                                .font(.caption)
                                .foregroundStyle(.orange)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                }
            }
        } else {
            LockedSetting(title, mode: .pc9821)
        }
    }

    private func refresh() {
        status = model.library.romStatus()
    }
}
