//
// MachineSettingsEditor.swift: the machine settings the Settings window and
// the menus edit.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// Machine settings loaded from the core, edited, and written back. The app
/// has one (AppModel.settingsEditor), which the Settings window and the menu
/// toggles share, so that the core has one writer.
@MainActor
@Observable
final class MachineSettingsEditor {
    /// The machine type whose settings these are (AppModel.machineType).
    private(set) var kind: CoreKind
    var settings: MachineSettings
    private(set) var applied: MachineSettings
    private(set) var isLoaded = false

    init(kind: CoreKind = .pc9821) {
        self.kind = kind
        let defaults = CoreCatalog(kind).appDefaults
        settings = defaults
        applied = defaults
    }

    /// What the machine type has (the panes show the rest disabled).
    var catalog: CoreCatalog { CoreCatalog(kind) }

    /// Another machine type's settings, not loaded yet: all at once, so
    /// that nothing edited for one machine type is written to the other's
    /// core (a commit writes nothing until load(_:)).
    func reset(kind: CoreKind) {
        isLoaded = false
        self.kind = kind
        applied = catalog.appDefaults
        settings = applied
    }

    /// Do not let a read that started before an edit replace that edit.
    func load(_ session: EmulatorSession) async {
        let kind = kind
        let before = settings
        guard session.isRunning, session.kind == kind,
              let values = try? await session.settings(CoreCatalog(kind).machineSettingsKeys),
              kind == self.kind, settings == before else { return }
        load(MachineSettings(values: values, kind: kind))
    }

    /// Use an existing snapshot, also used by previews and the app's
    /// self-test when there is no live machine.
    func load(_ values: MachineSettings) {
        kind = values.kind
        applied = values
        settings = values
        isLoaded = true
    }

    func didSetSoundFont(_ path: String) {
        guard isLoaded else { return }
        applied[text: "sf2_file"] = path
        settings[text: "sf2_file"] = path
    }

    /// Writes changed values to the core and, if save is set, to np2a.ini.
    /// Returns the keys written.
    func commit(to session: EmulatorSession, save: Bool = true) async throws -> [String] {
        let target = settings
        let changes = target.changes(from: applied)
        guard isLoaded, session.kind == target.kind, !changes.isEmpty else { return [] }
        // Enqueue the whole edit on this machine. A switch while the
        // command runs must not send the remaining keys to its successor.
        try await session.perform { core in
            for change in changes {
                try core.setSetting(change.key, to: change.value)
            }
            if save { try core.saveSettings() }
        }
        guard isLoaded, kind == target.kind else { return [] }
        applied = target
        return changes.map(\.key)
    }

    /// Sets the settings and preferences of pane to their defaults. The next
    /// commit writes the settings.
    func restoreDefaults(_ pane: SettingsPane, preferences: AppPreferences, scope: SettingsPane.RestoreScope = .all) {
        pane.restoreDefaults(&settings, preferences, scope: scope)
    }

    /// Sets keys to their defaults (the Restore buttons of the sheets).
    func restoreDefaults(of keys: [String]) {
        settings = settings.restoringDefaults(of: keys, using: catalog.appDefaults)
    }

    /// Whether every key of keys has its default.
    func isAtDefaults(_ keys: [String]) -> Bool {
        settings.keysDifferingFromDefaults(keys, using: catalog.appDefaults).isEmpty
    }

    // MARK: Bindings to settings without a typed property

    func bool(_ key: String) -> Binding<Bool> {
        Binding(get: { self.settings[bool: key] }, set: { self.settings[bool: key] = $0 })
    }

    func number(_ key: String) -> Binding<Int> {
        Binding(get: { self.settings[number: key] }, set: { self.settings[number: key] = $0 })
    }

    /// For sliders.
    func double(_ key: String) -> Binding<Double> {
        Binding(get: { Double(self.settings[number: key]) },
                set: { self.settings[number: key] = Int($0.rounded()) })
    }

    func bytes(_ key: String) -> Binding<[UInt8]> {
        Binding(get: { self.settings[bytes: key] }, set: { self.settings[bytes: key] = $0 })
    }

    /// One byte of a byte list setting, as a number.
    func byte(_ key: String, _ index: Int) -> Binding<Int> {
        Binding(get: {
            let bytes = self.settings[bytes: key]
            return index < bytes.count ? Int(bytes[index]) : 0
        }, set: { value in
            var bytes = self.settings[bytes: key]
            guard index < bytes.count else { return }
            bytes[index] = UInt8(clamping: value)
            self.settings[bytes: key] = bytes
        })
    }

    func text(_ key: String) -> Binding<String> {
        Binding(get: { self.settings[text: key] }, set: { self.settings[text: key] = $0 })
    }

    /// One bit of a number setting (XSHIFT, optSPBVR ...).
    func bit(_ key: String, _ mask: Int) -> Binding<Bool> {
        Binding(get: { self.settings[number: key] & mask != 0 },
                set: { self.settings[number: key] = $0 ? self.settings[number: key] | mask : self.settings[number: key] & ~mask })
    }

    /// Whether the machine type's core has the setting.
    func has(_ key: String) -> Bool {
        catalog.has(key)
    }
}
