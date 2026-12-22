//
// AdvancedPane.swift: the Advanced pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// Exact scope names filter on the visible badge. A technical description
/// may also contain words such as "shared" without being a shared setting.
struct AdvancedSearch {
    let text: String
    private let scope: SettingsScope?

    init(_ query: String) {
        let text = query.trimmingCharacters(in: .whitespaces)
        self.text = text
        if text.localizedCaseInsensitiveCompare(SettingsScope.shared.title) == .orderedSame {
            scope = .shared
        } else if let mode = CoreKind.allCases.first(where: {
            text.localizedCaseInsensitiveCompare($0.displayName) == .orderedSame
        }) {
            scope = .machine(mode)
        } else {
            scope = nil
        }
    }

    func matches(_ value: String, _ key: String, scope row: SettingsScope? = nil) -> Bool {
        if let scope { return scope == row }
        return text.isEmpty || value.localizedStandardContains(text) || key.localizedStandardContains(text)
    }

    func matches(_ entry: AdvancedEntry, in catalog: CoreCatalog) -> Bool {
        let mode = catalog.availability(of: entry.key) == .live ? catalog.kind : catalog.kind.other
        return matches(entry.title, entry.key, scope: .machine(mode))
            || matches(entry.description, entry.key, scope: .machine(mode))
    }
}

/// The settings NP2kai for Windows keeps in np2kai.ini only (and the raw
/// values behind some controls of other panes), each with what it does, a
/// search field, and a revert button on the rows that differ from the
/// default.
struct AdvancedPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var router = SettingsRouter.shared

    var body: some View {
        @Bindable var preferences = model.preferences
        let search = AdvancedSearch(router.advancedSearch)
        let sections = visibleSections(matching: search)
        Form {
            if sections.contains(where: { !isLocked($0) }) {
                Section {
                    Label {
                        Text("Incorrect values can prevent the machine from starting. Most changes take effect at reset.")
                    } icon: {
                        Image(systemName: "exclamationmark.triangle")
                            .foregroundStyle(.yellow)
                    }
                    .font(.callout)
                    .foregroundStyle(.secondary)
                }
            }
            let saveHelp = String(localized: "In both modes, changes to machine settings last until you switch modes or quit. NP2A still saves shared preferences (READONLY).")
            let doNotSave = search.matches(String(localized: "Do not save machine settings"), "READONLY", scope: .shared)
                || search.matches(saveHelp, "READONLY", scope: .shared)
            let largeDisks = search.matches(String(localized: "Allow large hard disk images"), "MAKELHDD", scope: .shared)
                || search.matches(String(localized: "New Disk Image offers NHD hard disk images of up to 130,558 MB, the most 28-bit LBA addresses (NP2kai for Windows' MAKELHDD). Older PC-98 software cannot use disks that large."), "MAKELHDD", scope: .shared)
            if doNotSave || largeDisks {
                // Rows of NP2A's own, filtered one by one as the others.
                Section("NP2A-RS", scope: .shared) {
                    if doNotSave {
                        AdvancedRowLayout(key: "READONLY", title: String(localized: "Do not save machine settings"),
                                          description: saveHelp,
                                          help: String(localized: "np2kai.ini: READONLY"), isChanged: preferences.doNotSaveSettings,
                                          revert: { preferences.doNotSaveSettings = false }) {
                            Toggle("Do not save machine settings", isOn: $preferences.doNotSaveSettings)
                                .labelsHidden()
                        }
                    }
                    if largeDisks {
                        AdvancedRowLayout(key: "MAKELHDD", title: String(localized: "Allow large hard disk images"),
                                          description: String(localized: "New Disk Image offers NHD hard disk images of up to 130,558 MB, the most 28-bit LBA addresses (NP2kai for Windows' MAKELHDD). Older PC-98 software cannot use disks that large."),
                                          help: String(localized: "np2kai.ini: MAKELHDD"), isChanged: preferences.largeHardDisks,
                                          revert: { preferences.largeHardDisks = false }) {
                            Toggle("Allow large hard disk images", isOn: $preferences.largeHardDisks)
                                .labelsHidden()
                        }
                    }
                }
            }
            ForEach(sections) { section in
                let locked = isLocked(section)
                if locked && search.text.isEmpty {
                    // In PC-9801 mode the whole CPUID section belongs to
                    // the other core. Keep the names discoverable in search.
                    Section {
                        DisclosureGroup {
                            rows(section, lockedSection: true)
                        } label: {
                            SettingsHeader(title: Text(section.title), scope: .unavailable(editor.kind.other))
                        }
                    }
                } else {
                    Section {
                        rows(section, lockedSection: locked)
                    } header: {
                        SettingsHeader(title: Text(section.title),
                                       scope: locked ? .unavailable(editor.kind.other) : .machine(editor.kind))
                    }
                }
            }
            .disabled(!editor.isLoaded)
            let pasteKanji = search.matches(String(localized: "Paste kanji"), "knjpaste")
                || search.matches(String(localized: "How Paste as Keystrokes types kanji: left out, for BASIC, or for MS-DOS with an input method (NP2kai for Windows' knjpaste)."), "knjpaste")
            let floppyList = search.matches(String(localized: "List the floppy images in the disk's folder"), "dirfdlst")
                || search.matches(String(localized: "Lists the other floppy disk images in the folder of the inserted one, to switch to them (NP2kai for Windows' dirfdlst)."), "dirfdlst")
            if pasteKanji || floppyList {
                // Each row only where the search matches it, under a heading
                // of its own (not the section before it).
                Section("NP2kai for Windows only") {
                    if pasteKanji {
                        AdvancedRowLayout(key: "knjpaste", title: String(localized: "Paste kanji"),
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
                        AdvancedRowLayout(key: "dirfdlst", title: String(localized: "List the floppy images in the disk's folder"),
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
            if sections.isEmpty && !search.text.isEmpty && !pasteKanji && !floppyList && !doNotSave && !largeDisks {
                Text("No settings match “\(search.text)”.")
                    .foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .top) {
            TextField("Search", text: $router.advancedSearch, prompt: Text("Search by name, description or np2a.ini key"))
                .textFieldStyle(.roundedBorder)
                .accessibilityLabel("Search the Advanced settings")
                .settingsHelp(Text("Enter Shared, PC-9801 or PC-9821 to filter by the setting’s scope."))
                .padding(.horizontal, 20)
                .padding(.vertical, 8)
                .settingsBarBackground(edge: .top)
        }
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .advanced, model: model, editor: editor,
                               restoreMessage: restoreMessage, alwaysConfirm: true)
        }
        // Filtering keeps the height the whole pane had, so that the window
        // does not change size with every letter typed.
        .modifier(SettingsPaneHeight(holdsHeight: !search.text.isEmpty))
        .onChange(of: preferences.doNotSaveSettings) { _, _ in model.applySaveSettings() }
    }

    private var restoreMessage: LocalizedStringResource {
        if editor.kind == .pc9801 {
            return "Restoring the DIP switches also restores the CPU type (SW3-8). The clock multiplier and extended memory setting are kept. Some changes take effect when the machine is reset."
        }
        return "Settings shown here that other panes own (the CPU type, the clock multiplier, the memory size, the I/O port mask) keep their values. Some changes take effect when the machine is reset."
    }

    private func isLocked(_ section: AdvancedCatalog.Section) -> Bool {
        section.keys.allSatisfy { editor.catalog.availability(of: $0) != .live }
    }

    private func rows(_ section: AdvancedCatalog.Section, lockedSection: Bool) -> some View {
        ForEach(section.keys, id: \.self) { key in
            if let entry = AdvancedCatalog.entry(key, in: editor.kind),
               let info = editor.catalog.info(key) ?? CoreCatalog.sharedInfo(key) {
                AdvancedSettingRow(entry: entry, info: info, editor: editor, lockedSection: lockedSection)
            }
        }
    }

    /// The sections with the rows the search matches (all without one).
    private func visibleSections(matching search: AdvancedSearch) -> [AdvancedCatalog.Section] {
        AdvancedCatalog.sections.compactMap { section in
            let keys = section.keys.filter { key in
                guard CoreCatalog.sharedInfo(key) != nil, let entry = AdvancedCatalog.entry(key, in: editor.kind) else { return false }
                return search.matches(entry, in: editor.catalog)
            }
            return keys.isEmpty ? nil : AdvancedCatalog.Section(id: section.id, title: section.title, keys: keys)
        }
    }
}

/// The key stays visible for lookup. Descriptions, defaults and when a
/// change takes effect are in the help tag and VoiceOver hint.
struct AdvancedSettingRow: View {
    let entry: AdvancedEntry
    let info: SettingInfo
    @Bindable var editor: MachineSettingsEditor
    let lockedSection: Bool

    var body: some View {
        let defaultValue = editor.catalog.appDefaults[value: entry.key] ?? ""
        // A value kept by this core but not used is locked for both
        // editing and restoring, just like a key the core lacks.
        let isLocked = editor.catalog.availability(of: entry.key) != .live
        let memoryPaused = entry.key == "ExMemory" && editor.settings.selectsV30
        let isChanged = !isLocked && !memoryPaused && (editor.settings[value: entry.key] ?? "") != defaultValue
        AdvancedRowLayout(key: entry.key, title: entry.title, description: entry.description,
                          help: isLocked ? SettingsScope.unavailable(editor.kind.other).help
                              : (memoryPaused ? ownerNote : help(defaultValue)),
                          isChanged: isChanged,
                          revert: { editor.restoreDefaults(of: [entry.key]) }, isUnavailable: isLocked || memoryPaused) {
            if memoryPaused {
                Label("\(editor.settings.memoryMB) MB", systemImage: "pause.circle")
                    .foregroundStyle(.secondary)
                    .settingsHelp(Text("The V30 uses only 640 KB. Your extended memory setting is kept for the other CPU."))
            } else if !isLocked {
                AdvancedValueControl(key: entry.key, info: info, editor: editor, title: entry.title)
            } else if !lockedSection {
                SettingsScopeLabel(scope: .unavailable(editor.kind.other))
            }
        }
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
        return joinedSentences([String(localized: "np2a.ini: \(entry.key)\nDefault: \(shown)\n\(apply)"), ownerNote])
    }
}

/// The layout of an Advanced row.
struct AdvancedRowLayout<Control: View>: View {
    let key: String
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
                    .foregroundStyle(isUnavailable ? AnyShapeStyle(.secondary) : AnyShapeStyle(.primary))
                Text(verbatim: key)
                    .font(.caption.monospaced())
                    .foregroundStyle(.secondary)
            }
        }
        .settingsHelp(Text(help.isEmpty ? description : description + "\n\n" + help))
    }
}
