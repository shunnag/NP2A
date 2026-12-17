//
// AdvancedPane.swift: the Advanced pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// The settings NP2kai for Windows keeps in np2kai.ini only (and the raw
/// values behind some controls of other panes), each with what it does, a
/// search field, and a revert button on the rows that differ from the
/// default.
struct AdvancedPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var router = SettingsRouter.shared

    private var search: String { router.advancedSearch }

    var body: some View {
        @Bindable var preferences = model.preferences
        let sections = visibleSections
        Form {
            Section {
                Label {
                    Text("Wrong values can keep the emulated machine from starting. Most settings here take effect when the machine is reset; Restore Defaults sets this pane back.")
                } icon: {
                    Image(systemName: "exclamationmark.triangle")
                        .foregroundStyle(.yellow)
                }
                .font(.callout)
                .foregroundStyle(.secondary)
            }
            ForEach(sections) { section in
                Section(section.title) {
                    ForEach(section.keys, id: \.self) { key in
                        // A setting the machine type lacks keeps its row,
                        // disabled (AdvancedSettingRow).
                        if let entry = AdvancedCatalog.entry(key),
                           let info = editor.catalog.info(key) ?? CoreCatalog.sharedInfo(key) {
                            AdvancedSettingRow(entry: entry, info: info, editor: editor)
                        }
                    }
                }
                .disabled(!editor.isLoaded)
            }
            let doNotSave = matches(String(localized: "Do not save machine settings"), "READONLY")
                || matches(String(localized: "NP2A does not write np2a.ini: changes made in Settings and the menus last until NP2A quits (NP2kai for Windows' READONLY)."), "READONLY")
            let largeDisks = matches(String(localized: "Allow large hard disk images"), "MAKELHDD")
                || matches(String(localized: "New Disk Image offers NHD hard disk images of up to 130,558 MB, the most 28-bit LBA addresses (NP2kai for Windows' MAKELHDD). Older PC-98 software cannot use disks that large."), "MAKELHDD")
            if doNotSave || largeDisks {
                // Rows of NP2A's own, filtered one by one as the others.
                Section("NP2A") {
                    if doNotSave {
                        AdvancedRowLayout(title: String(localized: "Do not save machine settings"),
                                          description: String(localized: "NP2A does not write np2a.ini: changes made in Settings and the menus last until NP2A quits (NP2kai for Windows' READONLY)."),
                                          help: String(localized: "np2kai.ini: READONLY"), isChanged: preferences.doNotSaveSettings,
                                          revert: { preferences.doNotSaveSettings = false }) {
                            Toggle("Do not save machine settings", isOn: $preferences.doNotSaveSettings)
                                .labelsHidden()
                        }
                    }
                    if largeDisks {
                        AdvancedRowLayout(title: String(localized: "Allow large hard disk images"),
                                          description: String(localized: "New Disk Image offers NHD hard disk images of up to 130,558 MB, the most 28-bit LBA addresses (NP2kai for Windows' MAKELHDD). Older PC-98 software cannot use disks that large."),
                                          help: String(localized: "np2kai.ini: MAKELHDD"), isChanged: preferences.largeHardDisks,
                                          revert: { preferences.largeHardDisks = false }) {
                            Toggle("Allow large hard disk images", isOn: $preferences.largeHardDisks)
                                .labelsHidden()
                        }
                    }
                }
            }
            let pasteKanji = matches(String(localized: "Paste kanji"), "knjpaste")
                || matches(String(localized: "How Paste as Keystrokes types kanji: left out, for BASIC, or for MS-DOS with an input method (NP2kai for Windows' knjpaste)."), "knjpaste")
            let floppyList = matches(String(localized: "List the floppy images in the disk's folder"), "dirfdlst")
                || matches(String(localized: "Lists the other floppy disk images in the folder of the inserted one, to switch to them (NP2kai for Windows' dirfdlst)."), "dirfdlst")
            if pasteKanji || floppyList {
                // Each row only where the search matches it, under a heading
                // of its own (not the section before it).
                Section("NP2kai for Windows only") {
                    if pasteKanji {
                        AdvancedRowLayout(title: String(localized: "Paste kanji"),
                                          description: String(localized: "How Paste as Keystrokes types kanji: left out, for BASIC, or for MS-DOS with an input method (NP2kai for Windows' knjpaste)."),
                                          help: String(localized: "np2kai.ini: knjpaste"), isChanged: false, revert: {},
                                          isUnavailable: true) {
                            Picker("Paste kanji", selection: .constant(0)) {
                                Text("Leave out").tag(0)
                                Text("For BASIC").tag(1)
                                Text("For MS-DOS with an input method").tag(2)
                            }
                            .labelsHidden()
                            .fixedSize()
                        }
                    }
                    if floppyList {
                        AdvancedRowLayout(title: String(localized: "List the floppy images in the disk's folder"),
                                          description: String(localized: "Lists the other floppy disk images in the folder of the inserted one, to switch to them (NP2kai for Windows' dirfdlst)."),
                                          help: String(localized: "np2kai.ini: dirfdlst"), isChanged: false, revert: {},
                                          isUnavailable: true) {
                            Toggle("List the floppy images in the disk's folder", isOn: .constant(false))
                                .labelsHidden()
                        }
                    }
                    UnsupportedNote()
                }
                .disabled(true)
            }
            if sections.isEmpty && !search.isEmpty && !pasteKanji && !floppyList && !doNotSave && !largeDisks {
                Text("No settings match “\(search)”.")
                    .foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .top) {
            TextField("Search", text: $router.advancedSearch, prompt: Text("Search by name, description or np2a.ini key"))
                .textFieldStyle(.roundedBorder)
                .accessibilityLabel("Search the Advanced settings")
                .padding(.horizontal, 20)
                .padding(.vertical, 8)
                .settingsBarBackground(edge: .top)
        }
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .advanced, model: model, editor: editor,
                               restoreMessage: "Settings shown here that other panes own (the CPU type, the clock multiplier, the memory size, the I/O port mask) keep their values. Some changes take effect when the machine is reset.",
                               alwaysConfirm: true)
        }
        // Filtering keeps the height the whole pane had, so that the window
        // does not change size with every letter typed.
        .modifier(SettingsPaneHeight(holdsHeight: !search.trimmingCharacters(in: .whitespaces).isEmpty))
        .onChange(of: preferences.doNotSaveSettings) { _, _ in model.applySaveSettings() }
    }

    /// The sections with the rows the search matches (all without one).
    private var visibleSections: [AdvancedCatalog.Section] {
        AdvancedCatalog.sections.compactMap { section in
            let keys = section.keys.filter { key in
                guard CoreCatalog.sharedInfo(key) != nil, let entry = AdvancedCatalog.entry(key) else { return false }
                return matches(entry.title, key) || matches(entry.description, key)
            }
            return keys.isEmpty ? nil : AdvancedCatalog.Section(id: section.id, title: section.title, keys: keys)
        }
    }

    private func matches(_ text: String, _ key: String) -> Bool {
        let query = search.trimmingCharacters(in: .whitespaces)
        guard !query.isEmpty else { return true }
        return text.localizedStandardContains(query) || key.localizedStandardContains(query)
    }
}

/// A row: the title, the description under it, the control, and a revert
/// button where the value differs from the default; the help tag has the
/// np2a.ini key, the default and when a change takes effect.
struct AdvancedSettingRow: View {
    let entry: AdvancedEntry
    let info: SettingInfo
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        let defaultValue = MachineSettings(kind: editor.kind)[value: entry.key] ?? ""
        let isChanged = (editor.settings[value: entry.key] ?? "") != defaultValue
        // A setting the machine type's core does not read (GRCG_EGC and
        // color16b in PC-9821 mode, which NP2kai for Windows locks in its
        // PC-9821 builds) or does not have. Restore stays available.
        let isLocked = editor.catalog.availability(of: entry.key) != .live
        AdvancedRowLayout(title: entry.title, description: joinedSentences([entry.description, ownerNote, machineTypeNote]),
                          help: help(defaultValue), isChanged: isChanged,
                          revert: { editor.restoreDefaults(of: [entry.key]) }, isUnavailable: isLocked) {
            AdvancedValueControl(key: entry.key, info: info, editor: editor, title: entry.title)
                .disabled(isLocked)
        }
    }

    /// For a setting the machine type lacks: which machine type has it
    /// (a sentence after the description, joined as the language joins
    /// sentences: joinedSentences).
    private var machineTypeNote: String {
        guard editor.catalog.availability(of: entry.key) != .live else { return "" }
        return editor.kind == .pc9821 ? String(localized: "Only PC-9801 mode uses this setting.")
                                      : String(localized: "Only PC-9821 mode uses this setting.")
    }

    /// For the settings of other panes.
    private var ownerNote: String {
        guard let owner = SettingsPane.owner(of: entry.key), owner != .advanced else { return "" }
        return String(localized: "Also set in the \(owner.title) pane; its Restore Defaults restores it.")
    }

    private func help(_ defaultValue: String) -> String {
        let shown = defaultValue.isEmpty ? String(localized: "empty") : defaultValue
        let apply = info.apply == .reset ? String(localized: "Takes effect when the machine is reset.")
                                         : String(localized: "Takes effect at once.")
        return String(localized: "np2a.ini: \(entry.key)\nDefault: \(shown)\n\(apply)")
    }
}

/// The layout of an Advanced row.
struct AdvancedRowLayout<Control: View>: View {
    let title: String
    let description: String
    let help: String
    let isChanged: Bool
    let revert: () -> Void
    /// Dims the title, for a row whose control is disabled.
    var isUnavailable = false
    @ViewBuilder let control: Control

    var body: some View {
        LabeledContent {
            HStack(spacing: 6) {
                control
                Button {
                    revert()
                } label: {
                    Image(systemName: "arrow.uturn.backward.circle")
                }
                .buttonStyle(.borderless)
                .help("Restore the default value")
                .accessibilityLabel("Restore the default value of \(title)")
                // Shown only when changed; the room stays, so that the
                // controls do not move.
                .opacity(isChanged ? 1 : 0)
                .disabled(!isChanged)
                .accessibilityHidden(!isChanged)
            }
        } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                    .foregroundStyle(isUnavailable ? AnyShapeStyle(.tertiary) : AnyShapeStyle(.primary))
                Text(description)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .help(help.isEmpty ? description : description + "\n\n" + help)
    }
}
