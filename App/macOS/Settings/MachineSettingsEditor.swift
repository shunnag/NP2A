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
    var settings = MachineSettings(kind: .pc9821)
    private(set) var applied = MachineSettings(kind: .pc9821)
    private(set) var isLoaded = false

    /// Reads the settings from the core, dropping edits not yet written.
    func load(_ session: EmulatorSession) async {
        guard session.isRunning,
              let values = try? await session.settings(CoreCatalog(.pc9821).machineSettingsKeys) else { return }
        applied = MachineSettings(values: values, kind: .pc9821)
        settings = applied
        isLoaded = true
    }

    #if DEBUG
    /// Previews: settings as if read from the core (the defaults unless
    /// given).
    func loadForPreview(_ values: MachineSettings = MachineSettings(kind: .pc9821)) {
        applied = values
        settings = values
        isLoaded = true
    }
    #endif

    /// Writes changed values to the core and, if save is set, to np2a.ini.
    /// Returns the keys written.
    func commit(to session: EmulatorSession, save: Bool = true) async throws -> [String] {
        let target = settings
        let changes = target.changes(from: applied)
        guard isLoaded, !changes.isEmpty else { return [] }
        for change in changes {
            try await session.setSetting(change.key, to: change.value)
        }
        if save {
            try await session.saveSettings()
        }
        applied = target
        return changes.map(\.key)
    }

    /// Sets the settings and preferences of pane to their defaults. The next
    /// commit writes the settings.
    func restoreDefaults(_ pane: SettingsPane, preferences: AppPreferences) {
        pane.restoreDefaults(&settings, preferences)
    }

    /// Sets keys to their defaults (the Restore buttons of the sheets).
    func restoreDefaults(of keys: [String]) {
        settings = settings.restoringDefaults(of: keys)
    }

    /// Whether every key of keys has its default.
    func isAtDefaults(_ keys: [String]) -> Bool {
        settings.keysDifferingFromDefaults(keys).isEmpty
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

    /// Whether this build's core has the setting.
    static func has(_ key: String) -> Bool {
        EmulatorCore.settingInfo(key, kind: .pc9821) != nil
    }
}
