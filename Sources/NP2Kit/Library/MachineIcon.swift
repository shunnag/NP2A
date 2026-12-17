//
// MachineIcon.swift: the app icon for a machine type, and which artwork
// matches the person's icon style.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// NP2A's three icons (the Icon Composer files in App/macOS), and the rule
/// that picks the one the Dock shows while NP2A runs.
public enum MachineIcon: String, CaseIterable, Sendable {
    /// PC-9821Ra43: the PC-9821 machine type, and the bundle's icon (shown
    /// while NP2A is not running).
    case ra43 = "Neko98-Ra43"
    /// PC-9801RA2 (5.25-inch drives): the PC-9801 machine type.
    case ra2 = "Neko98-RA2"
    /// PC-9801DA/U2 (3.5-inch drives): the PC-9801 machine type with
    /// 1.44 MB floppy support on.
    case dau2 = "Neko98-DAU2"

    /// The icon of a machine as it was last reset: the PC-9821 machine
    /// shows the bundle's icon; the PC-9801 machine the DA/U2, the 3.5-inch
    /// model, while 1.44 MB floppy support (USE144FD, which only the
    /// PC-9801 core reads: io/fdc.c support144) is on, else the RA2, the
    /// 5.25-inch one. settingsAtReset are the settings the machine was last
    /// reset with (ResetTracker.baseline), so the icon changes at the reset
    /// that makes the setting take effect, not when it is merely changed; a
    /// machine with none recorded (a start that failed) shows the RA2.
    public static func icon(for kind: CoreKind, settingsAtReset: [String: String]) -> MachineIcon {
        switch kind {
        case .pc9821:
            return .ra43
        case .pc9801:
            switch settingsAtReset[floppy144Key]?.lowercased() {
            case "true", "1": return .dau2
            default: return .ra2
            }
        }
    }

    /// The setting of 1.44 MB floppy support.
    public static let floppy144Key = "USE144FD"
}

/// The icon style the person chose for app icons (System Settings >
/// Appearance > Icon & widget style), as far as NP2A can read it. macOS has
/// no public API for it; this reads the global preference the window server
/// keeps it in, AppleIconAppearanceTheme. Its values were found as strings
/// beside the key in SkyLight (macOS 27.4): RegularAutomatic, RegularLight,
/// RegularDark, ClearAutomatic, ClearLight, ClearDark, TintedAutomatic,
/// TintedLight and TintedDark; the key is absent with the default style.
/// What each value does was not observed (NP2A may not change the setting
/// to find out): read from the names, Regular is the Default and Dark
/// styles, the suffix is the light, dark or automatic variant.
public enum IconStyle {
    /// The global preference that holds the style.
    public static let themeKey = "AppleIconAppearanceTheme"

    /// Whether an icon NP2A sets on the Dock tile takes its dark artwork:
    /// for a dark style, and for an automatic one while the interface is
    /// dark; the light artwork for the default style (the key absent), a
    /// light style, and any value NP2A does not know. Clear and tinted icons
    /// cannot be drawn from NP2A's artwork; they take the light or the dark
    /// artwork the same way.
    public static func usesDarkArtwork(theme: String?, interfaceIsDark: Bool) -> Bool {
        guard let theme else { return false }
        if theme.hasSuffix("Dark") { return true }
        if theme.hasSuffix("Automatic") { return interfaceIsDark }
        return false
    }
}

/// The machine-type controls (Settings > Machine > Machine type and
/// Machine > Machine Type).
public enum MachineTypeSwitch {
    /// Whether the controls take a choice: whenever no switch is under way,
    /// whatever the session is doing (running, stopped, failed to start), so
    /// that a machine type that does not start can always be left.
    public static func controlsEnabled(switchInProgress: Bool) -> Bool {
        !switchInProgress
    }
}

extension CoreKind {
    /// The other machine type.
    public var other: CoreKind {
        switch self {
        case .pc9821: .pc9801
        case .pc9801: .pc9821
        }
    }

    /// The machine type's name, as NP2A shows it everywhere (not
    /// translated: a product family name).
    public var displayName: String {
        switch self {
        case .pc9821: "PC-9821"
        case .pc9801: "PC-9801"
        }
    }
}
