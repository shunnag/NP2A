//
// AppPreferences.swift: app and UI preferences (UserDefaults).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Observation

/// Keyboard layout choice: detected or fixed.
public enum LayoutPreference: String, CaseIterable, Identifiable, Sendable {
    case automatic, jis, ansi, iso
    public var id: String { rawValue }
}

/// Where preferences (and BookmarkStore's bookmarks) are kept: UserDefaults,
/// or memory only.
public protocol PreferenceStore: AnyObject {
    func object(forKey defaultName: String) -> Any?
    func string(forKey defaultName: String) -> String?
    func bool(forKey defaultName: String) -> Bool
    func double(forKey defaultName: String) -> Double
    func data(forKey defaultName: String) -> Data?
    func set(_ value: Any?, forKey defaultName: String)
    func removeObject(forKey defaultName: String)
}

extension UserDefaults: PreferenceStore {}

/// Preferences kept in memory only (previews, the self-test, tests).
public final class MemoryPreferenceStore: PreferenceStore {
    public private(set) var values: [String: Any] = [:]

    public init() {}

    public func object(forKey defaultName: String) -> Any? { values[defaultName] }
    public func string(forKey defaultName: String) -> String? { values[defaultName] as? String }
    public func bool(forKey defaultName: String) -> Bool { values[defaultName] as? Bool ?? false }
    public func double(forKey defaultName: String) -> Double { values[defaultName] as? Double ?? 0 }
    public func data(forKey defaultName: String) -> Data? { values[defaultName] as? Data }
    public func set(_ value: Any?, forKey defaultName: String) { values[defaultName] = value }
    public func removeObject(forKey defaultName: String) { values[defaultName] = nil }
}

/// Preferences of the app itself. Machine settings live in np2a.ini.
@MainActor
@Observable
public final class AppPreferences {
    /// A preference, by the name it is stored under ("NP2A." + rawValue).
    public enum Key: String, CaseIterable, Sendable {
        case filter, aspect, integerScalingInFullScreen, volume
        case isMuted = "muted"
        case pauseWhenInactive, pauseWhenMinimized, keyboardLayout, conversionKeys
        case mouseSpeed, clickToCapture, seamlessMouse, gamepadMode, remountFloppies, showsStatusBar
        case muteWhenInactive, confirmReset, f12Key, swapPageKeys, wheelAction, modifiedWheelAction
        case doNotSaveSettings, largeHardDisks, resume, gamepadButtons, gamepadDPad
        /// The machine type (CoreKind's raw value: pc9821 or pc9801). No
        /// pane's Restore Defaults returns it.
        case machineMode
        /// The RS backend is host policy, separate from the machine's reset defaults.
        case rsBackend

        var storeKey: String { "NP2A." + rawValue }
    }

    /// All preferences as one value.
    public struct Values: Equatable, Sendable {
        public var filter = ScreenFilter.sharpBilinear
        public var aspect = AspectMode.squarePixels
        public var integerScalingInFullScreen = false
        /// 0...1.
        public var volume = 0.8
        public var isMuted = false
        public var pauseWhenInactive = false
        public var pauseWhenMinimized = true
        public var keyboardLayout = LayoutPreference.automatic
        public var conversionKeys = ConversionKeyMapping.none
        public var mouseSpeed = 1.0
        public var clickToCapture = true
        public var seamlessMouse = false
        public var gamepadMode = GamepadMode.joystick
        public var remountFloppies = true
        public var showsStatusBar = true
        /// Mute the sound while another app is active (NP2kai for Windows:
        /// backgrnd bit 1, IDM_BGSOUND).
        public var muteWhenInactive = false
        /// Ask before resetting the machine (comfirm_; NP2kai for Windows
        /// also asks before quitting).
        public var confirmReset = true
        /// What F12 does (F12_COPY).
        public var f12Key = F12Key.vf2
        /// Page Up is ROLL DOWN and Page Down ROLL UP (xrollkey).
        public var swapPageKeys = false
        /// What the scroll wheel does (WHEELACT), and with Control or Shift
        /// held (WHEELAC2).
        public var wheelAction = WheelAction.none
        public var modifiedWheelAction = WheelAction.none
        /// Do not write np2a.ini (READONLY): machine settings changed in the
        /// Settings window last until NP2A quits.
        public var doNotSaveSettings = false
        /// Offer hard disk images larger than 32767 MB in the New Disk
        /// sheet (MAKELHDD).
        public var largeHardDisks = false
        /// Save the machine's state at quit and continue from it at the next
        /// launch (e_resume).
        public var resume = false
        /// What the game controller's face buttons press (Joy1_btn).
        public var gamepadButtons = GamepadButtonMapping.standard
        /// The D-pad moves the joystick as the stick does (Joy1POVC; NP2A
        /// has always read the D-pad, so it is on by default).
        public var gamepadDPad = true
        /// The machine type NP2A starts on launch.
        public var machineMode = CoreKind.pc9821
        public var rsBackend = RSBackend.automatic

        public init() {}

        /// The value of a preference as it is stored: a raw value, a Bool
        /// or a Double.
        public func stored(_ key: Key) -> AnyHashable {
            switch key {
            case .filter: filter.rawValue
            case .aspect: aspect.rawValue
            case .integerScalingInFullScreen: integerScalingInFullScreen
            case .volume: volume
            case .isMuted: isMuted
            case .pauseWhenInactive: pauseWhenInactive
            case .pauseWhenMinimized: pauseWhenMinimized
            case .keyboardLayout: keyboardLayout.rawValue
            case .conversionKeys: conversionKeys.rawValue
            case .mouseSpeed: mouseSpeed
            case .clickToCapture: clickToCapture
            case .seamlessMouse: seamlessMouse
            case .gamepadMode: gamepadMode.rawValue
            case .remountFloppies: remountFloppies
            case .showsStatusBar: showsStatusBar
            case .muteWhenInactive: muteWhenInactive
            case .confirmReset: confirmReset
            case .f12Key: f12Key.rawValue
            case .swapPageKeys: swapPageKeys
            case .wheelAction: wheelAction.rawValue
            case .modifiedWheelAction: modifiedWheelAction.rawValue
            case .doNotSaveSettings: doNotSaveSettings
            case .largeHardDisks: largeHardDisks
            case .resume: resume
            case .gamepadButtons: gamepadButtons.rawValue
            case .gamepadDPad: gamepadDPad
            case .machineMode: machineMode.rawValue
            case .rsBackend: rsBackend.rawValue
            }
        }
    }

    /// The defaults: what a preference that was never set has, and what
    /// Restore Defaults returns to.
    public nonisolated static let defaults = Values()

    @ObservationIgnored private let store: any PreferenceStore

    public var filter: ScreenFilter { didSet { save(.filter) } }
    public var aspect: AspectMode { didSet { save(.aspect) } }
    public var integerScalingInFullScreen: Bool { didSet { save(.integerScalingInFullScreen) } }
    public var volume: Double { didSet { save(.volume) } }
    public var isMuted: Bool { didSet { save(.isMuted) } }
    public var pauseWhenInactive: Bool { didSet { save(.pauseWhenInactive) } }
    public var pauseWhenMinimized: Bool { didSet { save(.pauseWhenMinimized) } }
    public var keyboardLayout: LayoutPreference { didSet { save(.keyboardLayout) } }
    public var conversionKeys: ConversionKeyMapping { didSet { save(.conversionKeys) } }
    public var mouseSpeed: Double { didSet { save(.mouseSpeed) } }
    public var clickToCapture: Bool { didSet { save(.clickToCapture) } }
    public var seamlessMouse: Bool { didSet { save(.seamlessMouse) } }
    public var gamepadMode: GamepadMode { didSet { save(.gamepadMode) } }
    public var remountFloppies: Bool { didSet { save(.remountFloppies) } }
    /// The main window shows the status bar (not in full screen).
    public var showsStatusBar: Bool { didSet { save(.showsStatusBar) } }
    public var muteWhenInactive: Bool { didSet { save(.muteWhenInactive) } }
    public var confirmReset: Bool { didSet { save(.confirmReset) } }
    public var f12Key: F12Key { didSet { save(.f12Key) } }
    public var swapPageKeys: Bool { didSet { save(.swapPageKeys) } }
    public var wheelAction: WheelAction { didSet { save(.wheelAction) } }
    public var modifiedWheelAction: WheelAction { didSet { save(.modifiedWheelAction) } }
    public var doNotSaveSettings: Bool { didSet { save(.doNotSaveSettings) } }
    public var largeHardDisks: Bool { didSet { save(.largeHardDisks) } }
    public var resume: Bool { didSet { save(.resume) } }
    public var gamepadButtons: GamepadButtonMapping { didSet { save(.gamepadButtons) } }
    public var gamepadDPad: Bool { didSet { save(.gamepadDPad) } }
    /// Written only when the machine type is switched (AppModel); reading it
    /// writes nothing.
    public var machineMode: CoreKind { didSet { save(.machineMode) } }
    public var rsBackend: RSBackend { didSet { save(.rsBackend) } }

    /// Reads the preferences from UserDefaults.standard.
    public convenience init() {
        self.init(store: UserDefaults.standard)
    }

    /// Reads the preferences from store; one that store lacks, or holds in a
    /// form it does not know, has its default.
    public init(store: any PreferenceStore) {
        self.store = store
        func string<T: RawRepresentable<String>>(_ key: Key, _ fallback: T) -> T {
            store.string(forKey: key.storeKey).flatMap { T(rawValue: $0) } ?? fallback
        }
        func bool(_ key: Key, _ fallback: Bool) -> Bool {
            store.object(forKey: key.storeKey) == nil ? fallback : store.bool(forKey: key.storeKey)
        }
        func double(_ key: Key, _ fallback: Double) -> Double {
            store.object(forKey: key.storeKey) == nil ? fallback : store.double(forKey: key.storeKey)
        }
        let d = Self.defaults
        filter = string(.filter, d.filter)
        aspect = string(.aspect, d.aspect)
        integerScalingInFullScreen = bool(.integerScalingInFullScreen, d.integerScalingInFullScreen)
        volume = double(.volume, d.volume)
        isMuted = bool(.isMuted, d.isMuted)
        pauseWhenInactive = bool(.pauseWhenInactive, d.pauseWhenInactive)
        pauseWhenMinimized = bool(.pauseWhenMinimized, d.pauseWhenMinimized)
        keyboardLayout = string(.keyboardLayout, d.keyboardLayout)
        conversionKeys = string(.conversionKeys, d.conversionKeys)
        mouseSpeed = double(.mouseSpeed, d.mouseSpeed)
        clickToCapture = bool(.clickToCapture, d.clickToCapture)
        seamlessMouse = bool(.seamlessMouse, d.seamlessMouse)
        gamepadMode = string(.gamepadMode, d.gamepadMode)
        remountFloppies = bool(.remountFloppies, d.remountFloppies)
        showsStatusBar = bool(.showsStatusBar, d.showsStatusBar)
        muteWhenInactive = bool(.muteWhenInactive, d.muteWhenInactive)
        confirmReset = bool(.confirmReset, d.confirmReset)
        f12Key = string(.f12Key, d.f12Key)
        swapPageKeys = bool(.swapPageKeys, d.swapPageKeys)
        wheelAction = string(.wheelAction, d.wheelAction)
        modifiedWheelAction = string(.modifiedWheelAction, d.modifiedWheelAction)
        doNotSaveSettings = bool(.doNotSaveSettings, d.doNotSaveSettings)
        largeHardDisks = bool(.largeHardDisks, d.largeHardDisks)
        resume = bool(.resume, d.resume)
        gamepadButtons = string(.gamepadButtons, d.gamepadButtons)
        gamepadDPad = bool(.gamepadDPad, d.gamepadDPad)
        machineMode = string(.machineMode, d.machineMode)
        rsBackend = string(.rsBackend, d.rsBackend)
    }

    /// The current preferences.
    public var values: Values {
        var v = Values()
        v.filter = filter
        v.aspect = aspect
        v.integerScalingInFullScreen = integerScalingInFullScreen
        v.volume = volume
        v.isMuted = isMuted
        v.pauseWhenInactive = pauseWhenInactive
        v.pauseWhenMinimized = pauseWhenMinimized
        v.keyboardLayout = keyboardLayout
        v.conversionKeys = conversionKeys
        v.mouseSpeed = mouseSpeed
        v.clickToCapture = clickToCapture
        v.seamlessMouse = seamlessMouse
        v.gamepadMode = gamepadMode
        v.remountFloppies = remountFloppies
        v.showsStatusBar = showsStatusBar
        v.muteWhenInactive = muteWhenInactive
        v.confirmReset = confirmReset
        v.f12Key = f12Key
        v.swapPageKeys = swapPageKeys
        v.wheelAction = wheelAction
        v.modifiedWheelAction = modifiedWheelAction
        v.doNotSaveSettings = doNotSaveSettings
        v.largeHardDisks = largeHardDisks
        v.resume = resume
        v.gamepadButtons = gamepadButtons
        v.gamepadDPad = gamepadDPad
        v.machineMode = machineMode
        v.rsBackend = rsBackend
        return v
    }

    /// Returns keys to their defaults (and saves them).
    public func restoreDefaults(_ keys: some Sequence<Key>) {
        let d = Self.defaults
        for key in keys {
            switch key {
            case .filter: filter = d.filter
            case .aspect: aspect = d.aspect
            case .integerScalingInFullScreen: integerScalingInFullScreen = d.integerScalingInFullScreen
            case .volume: volume = d.volume
            case .isMuted: isMuted = d.isMuted
            case .pauseWhenInactive: pauseWhenInactive = d.pauseWhenInactive
            case .pauseWhenMinimized: pauseWhenMinimized = d.pauseWhenMinimized
            case .keyboardLayout: keyboardLayout = d.keyboardLayout
            case .conversionKeys: conversionKeys = d.conversionKeys
            case .mouseSpeed: mouseSpeed = d.mouseSpeed
            case .clickToCapture: clickToCapture = d.clickToCapture
            case .seamlessMouse: seamlessMouse = d.seamlessMouse
            case .gamepadMode: gamepadMode = d.gamepadMode
            case .remountFloppies: remountFloppies = d.remountFloppies
            case .showsStatusBar: showsStatusBar = d.showsStatusBar
            case .muteWhenInactive: muteWhenInactive = d.muteWhenInactive
            case .confirmReset: confirmReset = d.confirmReset
            case .f12Key: f12Key = d.f12Key
            case .swapPageKeys: swapPageKeys = d.swapPageKeys
            case .wheelAction: wheelAction = d.wheelAction
            case .modifiedWheelAction: modifiedWheelAction = d.modifiedWheelAction
            case .doNotSaveSettings: doNotSaveSettings = d.doNotSaveSettings
            case .largeHardDisks: largeHardDisks = d.largeHardDisks
            case .resume: resume = d.resume
            case .gamepadButtons: gamepadButtons = d.gamepadButtons
            case .gamepadDPad: gamepadDPad = d.gamepadDPad
            case .machineMode: machineMode = d.machineMode
            case .rsBackend: rsBackend = d.rsBackend
            }
        }
    }

    /// Whether every one of keys has its default.
    public func isAtDefaults(_ keys: some Sequence<Key>) -> Bool {
        let v = values
        return keys.allSatisfy { v.stored($0) == Self.defaults.stored($0) }
    }

    private func save(_ key: Key) {
        store.set(values.stored(key).base, forKey: key.storeKey)
    }

    #if os(macOS)
    /// The physical layout to use.
    public var effectiveLayout: KeyboardLayoutType {
        switch keyboardLayout {
        case .automatic: MacKeyboardLayout.current()
        case .jis: .jis
        case .ansi: .ansi
        case .iso: .iso
        }
    }
    #endif
}
