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

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Behavior") {
                Toggle("Pause when the window is minimized", isOn: $preferences.pauseWhenMinimized)
                Toggle("Pause when NP2A is in the background", isOn: $preferences.pauseWhenInactive)
                Toggle("Mute when NP2A is in the background", isOn: $preferences.muteWhenInactive)
                Toggle("Ask before resetting the machine", isOn: $preferences.confirmReset)
            }
            Section {
                Toggle("Resume the machine where it stopped", isOn: $preferences.resume)
            } footer: {
                Text("When NP2A quits, it saves the machine's state, and the next launch continues from it. The disk images must still be where they were.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section {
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
            Section("ROM files") {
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
            Section {
                LabeledContent("Font file") {
                    let path = editor.settings[text: "fontfile"]
                    Text(path.isEmpty ? String(localized: "font.rom in the ROM folder")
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
            } header: {
                Text("Font")
            } footer: {
                Text("A font ROM of the PC-98, or a font file of another computer NP2kai reads (such as a bitmap). Takes effect when the machine is reset.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .general, model: model, editor: editor,
                               resetMessage: "The font changes when the machine is reset.",
                               restoreMessage: "NP2A reads font.rom from the ROM folder again when the machine is reset.",
                               resetNoticeOnlyWhenPending: true)
        }
        .modifier(SettingsPaneHeight())
        .onAppear(perform: refresh)
        .onChange(of: preferences.muteWhenInactive) { _, _ in model.applyPreferences() }
    }

    private func refresh() {
        status = model.library.romStatus()
    }
}
