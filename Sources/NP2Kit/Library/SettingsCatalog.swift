//
// SettingsCatalog.swift: what each pane of the Settings window covers.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// The panes of the Settings window. Each core setting belongs to one pane
/// (coreKeys); Restore Defaults restores the live keys of that pane (except
/// keptKeys) and nothing else: never disk images, bookmarks, recent
/// items, the ROM folder or the SoundFont. The Advanced pane also shows a few settings another pane owns
/// (advancedAlsoShows), as raw values.
public enum SettingsPane: String, CaseIterable, Hashable, Sendable {
    case general, machine, display, sound, drives, input, devices, advanced

    /// The CPUID settings a CPU type sets (np2a_cpu_preset_apply), which the
    /// Machine pane's CPU type picker owns.
    public static let cpuPresetKeys = [
        "cpu_fami", "cpu_mode", "cpu_step", "cpu_feat", "cpu_f_ex", "cpu_fecx", "cpu_fxcx", "cpu_eflg", "cpu_brid",
    ]

    /// The MIDI boards and their switches. The host synthesizer and
    /// per-port module choices can change independently of the boards.
    public static let midiBoardKeys = ["USEMPU98", "optMPU98", "USE_SMPU", "opt_SMPU", "SMPUMUTB"]

    /// The core settings the pane owns, of either machine type: keys of the
    /// universe (CoreCatalog.allKeys), whatever the machine type, so that a
    /// pane shows a key one machine type lacks or does not read disabled,
    /// not hidden (CoreCatalog.availability says which). Keys this build
    /// lacks (USEFMGEN without fmgen, the Sound Blaster 16 ones without it,
    /// the MIDI ones without MIDI output) are left out.
    /// Docs/settings-map.tsv lists them as pane:<Pane> (advanced for the
    /// Advanced pane), or gated:<feature> for gatedKeys.
    public var coreKeys: [String] {
        let keys: [String] = switch self {
        case .general: ["fontfile", "FONT_ROM", "USE_BIOS", "IDE_BIOS", "SND_ROM", "SCSI_ROM", "GPIB_ROM", "PCI_ROM"]
        case .machine:
            ["pc_model", "clk_base", "clk_mult", "rs_cpus", "rs_apic", "ExMemory", "FPU_TYPE", "SYSIOMSK",
             "ITF_WORK", "memckspd", "calendar", "CAL_VOFS", "USE98PCI", "PCI_PCMC", "P_BIOS32", "rs_v2"]
                + Self.cpuPresetKeys
        case .display:
            ["skipline", "skplight", "LCD_MODE", "DispSync", "Real_Pal", "uPD72020", "VSIRQEND", "USEPEGCP", "GDCWOVRG",
             "VRAMwait", "RPal_tim", "USE_CLGD", "CLGDTYPE", "CLGDFCUR", "WAB_ANSW", "rs_nd2"]
        case .sound:
            ["SNDboard", "USEFMGEN", "volume_F", "volume_S", "volume_A", "volume_P", "volume_R", "volume_V",
             "DAVOLUME", "Seek_Snd", "Seek_Vol", "BEEP_vol", "NBEEPOFS", "SampleHz", "Latencys"]
                + BoardSection.allCases.flatMap(\.keys)
        case .drives: DiskSlot.ideTypeKeys + ["AIDEBIOS", "IDERWAIT", "IDEWWAIT", "USECDECC", "USE144FD", "USENP2ST"]
        case .input: ["KEY_MODE", "XSHIFT", "MS_RAPID", "SLOWMOUS", "btn_MODE", "btnRAPID", "GAMEPORT", "ANLG_JOY", "rs_clip", "rs_joy"]
        case .devices:
            // mpu98mod before sf2_file: the self-test changes the first
            // setting of a pane that applies at once.
            Self.midiBoardKeys + ["mpu98mod", "smpuAmod", "smpuBmod", "sf2_file",
                                  "pc9861_e", "pc9861_s", "use_hdrv", "hdrvroot", "hdrv_acc", "usehdrvn"]
        case .advanced: Self.advancedKeys
        }
        return keys.filter { CoreCatalog.sharedInfo($0) != nil }
    }

    /// Settings the pane shows that its Restore Defaults keeps: the
    /// active SoundFont (sf2_file) comes from the shared SoundFontStore.
    /// The bank and the custom bookmark survive Restore Defaults.
    public static let keptKeys: Set<String> = ["sf2_file"]

    /// The pane's restorable settings across both machine types.
    public var restoredKeys: [String] {
        coreKeys.filter { !Self.keptKeys.contains($0) }
    }

    /// A core can store a value it does not use. Keep such values behind
    /// their locks, including non-default ones from imported settings.
    public func restoredKeys(in kind: CoreKind) -> [String] {
        let catalog = CoreCatalog(kind)
        // A ROM BIOS can silently leave a two-CPU PC-9821 running just
        // one CPU. Machine restores the prerequisite shown in Advanced.
        let bios = self == .machine && catalog.hasRSSettings ? ["USE_BIOS"] : []
        return (restoredKeys + bios).filter { catalog.availability(of: $0) == .live }
    }

    /// The settings of the pane shown disabled, because NP2A lacks the
    /// feature they need (Docs/settings-map.tsv: gated).
    public var gatedKeys: [String] {
        switch self {
        case .display: ["WAB_ANSW"]
        case .sound: ["Seek_Snd", "Seek_Vol"]
        default: []
        }
    }

    /// The settings the Advanced pane owns, in its order.
    static let advancedKeys = [
        // Machine
        "DIPswtch", "MEMswtch", "BIOSIOEM", "USERAM_D", "WINNTFIX", "MODELNUM",
        "SBEEPLEN", "SBEEPADJ",
        // CPU
        "cpu_vend", "cpu_bran", "CONSTTSC", "USEMOVCS",
        // Display
        "GRCG_EGC", "color16b", "BG_COLOR", "FG_COLOR", "GDMELOFS", "GANBBSEX", "USEMODEX",
        // Sound
        "xspeaker", "optsb16A", "optMPUAT",
        // Drives
        "FDDRIVE1", "FDDRIVE2", "FDDRIVE3", "FDDRIVE4", "IDEBADDR", "CDDTSKIP", "RASCSI92",
        // Input
        "keyrepeat_enable", "keyrepeat_delay", "keyrepeat_interval",
        // GPIB
        "GPIB_IRQ", "GPIBMODE", "GPIBADDR", "GPIBEXIO",
        // Fonts
        "fontface",
    ]

    /// Settings of other panes that the Advanced pane shows as raw values
    /// too: the exact clock multiplier and memory size, the I/O decoding
    /// mask, BIOS image switch and the CPUID values of the CPU type.
    public static let advancedAlsoShows = ["USE_BIOS", "clk_mult", "ExMemory", "SYSIOMSK"] + cpuPresetKeys

    /// The core settings of the pane that take effect at the next reset
    /// (and that Restore Defaults restores).
    public var resetKeys: [String] {
        restoredKeys.filter(MachineSettings.takesEffectAtReset)
    }

    /// The app preferences the pane has controls for.
    public var preferenceKeys: [AppPreferences.Key] {
        switch self {
        case .general: [.pauseWhenMinimized, .pauseWhenInactive, .muteWhenInactive, .confirmReset, .resume]
        case .machine: []
        case .display: [.filter, .aspect, .integerScalingInFullScreen]
        case .sound: [.volume, .isMuted]
        case .drives: [.remountFloppies]
        case .input:
            [.keyboardLayout, .conversionKeys, .f12Key, .swapPageKeys, .mouseSpeed, .clickToCapture, .seamlessMouse,
             .wheelAction, .modifiedWheelAction, .gamepadMode, .gamepadButtons, .gamepadDPad]
        case .devices: []
        case .advanced: [.doNotSaveSettings, .largeHardDisks]
        }
    }

    /// Restore Defaults can target just one part of a mixed pane. The
    /// machine is always the editor's current machine, never the other one.
    public enum RestoreScope: Sendable {
        case shared, machine, all
    }

    /// Only the affected bits of the guest's DIP switches belong to a
    /// second pane. Keep the rest, even after SWITCH.COM has edited them.
    private func restoringSwitches(in settings: MachineSettings, from defaults: MachineSettings) -> MachineSettings {
        var result = settings
        let rs = CoreCatalog(settings.kind).hasRSSettings
        if self == .machine && (rs || showsV30Switch(in: settings.kind)), settings.selectsV30 != defaults.selectsV30 {
            result.selectsV30 = defaults.selectsV30
        }
        if self == .drives && rs, settings.ideEnabled != defaults.ideEnabled {
            result.ideEnabled = defaults.ideEnabled
        }
        return result
    }

    private func changedKeys(_ settings: MachineSettings) -> [String] {
        let defaults = CoreCatalog(settings.kind).appDefaults
        var keys = settings.keysDifferingFromDefaults(restoredKeys(in: settings.kind), using: defaults)
        if restoringSwitches(in: settings, from: defaults) != settings { keys.append(Self.dipSwitchesKey) }
        return keys
    }

    /// Whether the pane matches what the app gives a new machine.
    @MainActor
    public func isAtDefaults(_ settings: MachineSettings, _ preferences: AppPreferences,
                             scope: RestoreScope = .all) -> Bool {
        (scope == .shared || changedKeys(settings).isEmpty)
            && (scope == .machine || preferences.isAtDefaults(preferenceKeys))
    }

    /// Whether restoring the defaults changes a setting that takes effect
    /// only at the next reset; the Settings window asks before it does that.
    public func restoreTakesEffectAtReset(_ settings: MachineSettings, scope: RestoreScope = .all) -> Bool {
        guard scope != .shared else { return false }
        return changedKeys(settings).contains(where: MachineSettings.takesEffectAtReset)
    }

    /// Sets the pane's settings and preferences to their defaults. The
    /// caller writes settings to the core (MachineSettings.changes(from:)).
    @MainActor
    public func restoreDefaults(_ settings: inout MachineSettings, _ preferences: AppPreferences,
                                scope: RestoreScope = .all) {
        if scope != .shared {
            let defaults = CoreCatalog(settings.kind).appDefaults
            settings = settings.restoringDefaults(of: restoredKeys(in: settings.kind), using: defaults)
            settings = restoringSwitches(in: settings, from: defaults)
        }
        if scope != .machine {
            preferences.restoreDefaults(preferenceKeys)
        }
    }

    // MARK: The V30 switch

    /// The DIP switches, which the Advanced pane owns as a whole.
    static let dipSwitchesKey = "DIPswtch"

    /// Whether the pane shows DIP switch SW3-8, the V30 switch
    /// (MachineSettings.selectsV30), as a control of its own: the Machine
    /// pane's CPU choice in a machine type without CPU type presets (the
    /// PC-9801 machine: the 80286 or the V30). The switch is one bit of
    /// DIPswtch, which the Advanced pane owns: the Machine pane's Restore
    /// Defaults restores that bit, and no other.
    public func showsV30Switch(in kind: CoreKind) -> Bool {
        self == .machine && CoreCatalog(kind).cpuPresets.isEmpty && CoreCatalog(kind).has(Self.dipSwitchesKey)
    }

    /// The pane that owns a core setting, or nil for one no pane shows
    /// (hidden settings and disk image paths).
    public static func owner(of key: String) -> SettingsPane? {
        allCases.first { $0.coreKeys.contains(key) }
    }
}
