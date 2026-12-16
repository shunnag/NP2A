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

/// Where preferences are kept: UserDefaults, or memory only.
public protocol PreferenceStore: AnyObject {
    func object(forKey defaultName: String) -> Any?
    func string(forKey defaultName: String) -> String?
    func bool(forKey defaultName: String) -> Bool
    func double(forKey defaultName: String) -> Double
    func set(_ value: Any?, forKey defaultName: String)
}

extension UserDefaults: PreferenceStore {}

/// Preferences kept in memory only (the self-test, tests).
public final class MemoryPreferenceStore: PreferenceStore {
    public private(set) var values: [String: Any] = [:]

    public init() {}

    public func object(forKey defaultName: String) -> Any? { values[defaultName] }
    public func string(forKey defaultName: String) -> String? { values[defaultName] as? String }
    public func bool(forKey defaultName: String) -> Bool { values[defaultName] as? Bool ?? false }
    public func double(forKey defaultName: String) -> Double { values[defaultName] as? Double ?? 0 }
    public func set(_ value: Any?, forKey defaultName: String) { values[defaultName] = value }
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
        case mouseSpeed, clickToCapture, gamepadMode, remountFloppies, showsStatusBar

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
        public var gamepadMode = GamepadMode.joystick
        public var remountFloppies = true
        public var showsStatusBar = true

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
            case .gamepadMode: gamepadMode.rawValue
            case .remountFloppies: remountFloppies
            case .showsStatusBar: showsStatusBar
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
    public var gamepadMode: GamepadMode { didSet { save(.gamepadMode) } }
    public var remountFloppies: Bool { didSet { save(.remountFloppies) } }
    /// The main window shows the status bar (not in full screen).
    public var showsStatusBar: Bool { didSet { save(.showsStatusBar) } }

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
        gamepadMode = string(.gamepadMode, d.gamepadMode)
        remountFloppies = bool(.remountFloppies, d.remountFloppies)
        showsStatusBar = bool(.showsStatusBar, d.showsStatusBar)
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
        v.gamepadMode = gamepadMode
        v.remountFloppies = remountFloppies
        v.showsStatusBar = showsStatusBar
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
            case .gamepadMode: gamepadMode = d.gamepadMode
            case .remountFloppies: remountFloppies = d.remountFloppies
            case .showsStatusBar: showsStatusBar = d.showsStatusBar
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
