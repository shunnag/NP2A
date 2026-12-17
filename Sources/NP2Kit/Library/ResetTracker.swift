//
// ResetTracker.swift: which changes wait for the next reset.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// Works out whether a reset is pending from values, not from a flag: the
/// settings that take effect at a reset (and the hard disk images) are
/// compared with the values the machine was last reset with, so that
/// undoing a change (44.1 to 48 to 44.1 kHz, or Restore Defaults back to the
/// running values) clears it.
///
/// The guest writes some of these settings itself (the memory switches, the
/// calendar offset: SettingInfo.guestOwned); a change of the guest's is not
/// pending. Such a key counts only after NP2A wrote it, and only while it
/// differs from the value it had before NP2A's first write since the reset.
public struct ResetTracker: Sendable, Equatable, Codable {
    /// Settings that take effect at a reset, as the machine was reset with
    /// them (guest-owned ones left out).
    public private(set) var baseline: [String: String] = [:]
    /// Hard disk image paths by slot name, as at the reset.
    public private(set) var baselineImages: [String: String] = [:]
    /// Guest-owned keys NP2A wrote since the reset, with their values before
    /// NP2A's first write.
    public private(set) var guestEdits: [String: String] = [:]
    /// Whether a reset has been recorded; until then nothing is pending.
    public private(set) var isStarted = false
    /// Images the machine was reset with but could not open, by slot name,
    /// while the slot still names them as at the reset: the machine runs
    /// without them (their baselineImages entry is empty), and a reset
    /// would not change that either. nil when there are none, and in
    /// records written before NP2A kept them (the resume file).
    public private(set) var unopenedImages: [String: String]?

    public init() {}

    /// The machine started or was reset with these settings and images.
    public mutating func machineWasReset(settings: [String: String], images: [String: String]) {
        baseline = settings.filter { Self.counts($0.key) && !Self.isGuestOwned($0.key) }
        baselineImages = images
        guestEdits = [:]
        unopenedImages = nil
        isStarted = true
    }

    /// The machine could not open the image at path in slot at the last
    /// reset (the core said so, or NP2A cannot read it): it runs with no
    /// image there. Removing the image then waits for nothing; the same
    /// path waits for nothing either until NP2A sets the slot again
    /// (imageChanged).
    public mutating func imageNotOpened(slot: String, path: String) {
        guard isStarted, !path.isEmpty, baselineImages[slot] == path else { return }
        baselineImages[slot] = ""
        unopenedImages = (unopenedImages ?? [:]).merging([slot: path]) { $1 }
    }

    /// NP2A set the image of slot (attached, chosen again or removed): an
    /// image the machine could not open counts like any other from now on,
    /// so that choosing it again (which gives NP2A access) waits for a
    /// reset.
    public mutating func imageChanged(slot: String) {
        unopenedImages?.removeValue(forKey: slot)
        if unopenedImages?.isEmpty == true { unopenedImages = nil }
    }

    /// NP2A wrote keys (before: their values before the write).
    public mutating func wrote(_ keys: [String], before: [String: String]) {
        for key in keys where Self.counts(key) && Self.isGuestOwned(key) && guestEdits[key] == nil {
            guestEdits[key] = before[key] ?? ""
        }
    }

    /// The settings and slots whose changes wait for a reset, sorted.
    public func pending(settings: [String: String], images: [String: String]) -> [String] {
        guard isStarted else { return [] }
        var keys = baseline.keys.filter { settings[$0] != nil && settings[$0] != baseline[$0] }
        keys += guestEdits.keys.filter { settings[$0] != nil && settings[$0] != guestEdits[$0] }
        for slot in Set(images.keys).union(baselineImages.keys) {
            let image = images[slot] ?? ""
            guard image != (baselineImages[slot] ?? ""), image != unopenedImages?[slot] else { continue }
            keys.append(slot)
        }
        return keys.sorted()
    }

    /// Settings whose changes take effect at a reset (the same in both
    /// machine types: CoreCatalog.sharedInfo).
    static func counts(_ key: String) -> Bool {
        MachineSettings.takesEffectAtReset(key) && CoreCatalog.sharedInfo(key) != nil
    }

    static func isGuestOwned(_ key: String) -> Bool {
        CoreCatalog.sharedInfo(key)?.guestOwned ?? false
    }
}
