//
// SettingsCatalog.swift: what each pane of the Settings window covers.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// The panes of the Settings window. Each pane's scope is defined here once;
/// the pane shows these settings, and its Restore Defaults restores them and
/// nothing else: never disk images, bookmarks, recent items or the ROM
/// folder.
public enum SettingsPane: String, CaseIterable, Hashable, Sendable {
    case machine, display, sound, drives, input, files

    /// The core settings (np2a.ini keys) the pane has controls for. Keys this
    /// build lacks (USEFMGEN without fmgen) are left out. Docs/settings-map.tsv
    /// lists them as pane:<Pane>, together with the image paths.
    public var coreKeys: [String] {
        let keys: [String] = switch self {
        case .machine: ["pc_model", "clk_base", "clk_mult", "ExMemory", "FPU_TYPE"]
        case .display: ["skipline", "skplight", "LCD_MODE"]
        case .sound:
            ["SNDboard", "volume_F", "volume_S", "volume_A", "volume_P", "volume_R", "BEEP_vol",
             "SampleHz", "Latencys", "USEFMGEN"]
        case .drives: DiskSlot.ideTypeKeys
        case .input, .files: []
        }
        return keys.filter { EmulatorCore.settingInfo($0) != nil }
    }

    /// The core settings of the pane that take effect at the next reset.
    public var resetKeys: [String] {
        coreKeys.filter(MachineSettings.takesEffectAtReset)
    }

    /// The app preferences the pane has controls for.
    public var preferenceKeys: [AppPreferences.Key] {
        switch self {
        case .machine: []
        case .display: [.filter, .aspect, .integerScalingInFullScreen]
        case .sound: [.volume, .isMuted]
        case .drives: [.remountFloppies]
        case .input: [.keyboardLayout, .conversionKeys, .mouseSpeed, .clickToCapture, .gamepadMode]
        case .files: [.pauseWhenMinimized, .pauseWhenInactive]
        }
    }

    /// Whether every setting of the pane has its default.
    @MainActor
    public func isAtDefaults(_ settings: MachineSettings, _ preferences: AppPreferences) -> Bool {
        settings.keysDifferingFromDefaults(coreKeys).isEmpty && preferences.isAtDefaults(preferenceKeys)
    }

    /// Whether restoring the defaults changes a setting that takes effect
    /// only at the next reset; the Settings window asks before it does that.
    public func restoreTakesEffectAtReset(_ settings: MachineSettings) -> Bool {
        !settings.keysDifferingFromDefaults(resetKeys).isEmpty
    }

    /// Sets the pane's settings and preferences to their defaults. The
    /// caller writes settings to the core (MachineSettings.changes(from:)).
    @MainActor
    public func restoreDefaults(_ settings: inout MachineSettings, _ preferences: AppPreferences) {
        settings = settings.restoringDefaults(of: coreKeys)
        preferences.restoreDefaults(preferenceKeys)
    }
}
