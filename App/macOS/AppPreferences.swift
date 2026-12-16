//
// AppPreferences.swift: app and UI preferences (UserDefaults).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Kit
import Observation

/// Keyboard layout choice: detected or fixed.
enum LayoutPreference: String, CaseIterable, Identifiable {
    case automatic, jis, ansi, iso
    var id: String { rawValue }
}

/// Preferences of the app itself. Machine settings live in np2a.ini.
@MainActor
@Observable
final class AppPreferences {
    @ObservationIgnored private let defaults: UserDefaults

    var filter: ScreenFilter { didSet { save(filter.rawValue, "filter") } }
    var aspect: AspectMode { didSet { save(aspect.rawValue, "aspect") } }
    var integerScalingInFullScreen: Bool { didSet { save(integerScalingInFullScreen, "integerScalingInFullScreen") } }
    var volume: Double { didSet { save(volume, "volume") } }
    var isMuted: Bool { didSet { save(isMuted, "muted") } }
    var pauseWhenInactive: Bool { didSet { save(pauseWhenInactive, "pauseWhenInactive") } }
    var pauseWhenMinimized: Bool { didSet { save(pauseWhenMinimized, "pauseWhenMinimized") } }
    var keyboardLayout: LayoutPreference { didSet { save(keyboardLayout.rawValue, "keyboardLayout") } }
    var conversionKeys: ConversionKeyMapping { didSet { save(conversionKeys.rawValue, "conversionKeys") } }
    var mouseSpeed: Double { didSet { save(mouseSpeed, "mouseSpeed") } }
    var clickToCapture: Bool { didSet { save(clickToCapture, "clickToCapture") } }
    var gamepadMode: GamepadMode { didSet { save(gamepadMode.rawValue, "gamepadMode") } }
    var remountFloppies: Bool { didSet { save(remountFloppies, "remountFloppies") } }
    /// The main window shows the status bar (not in full screen).
    var showsStatusBar: Bool { didSet { save(showsStatusBar, "showsStatusBar") } }

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        func string(_ key: String) -> String? { defaults.string(forKey: "NP2A." + key) }
        func bool(_ key: String, _ fallback: Bool) -> Bool {
            defaults.object(forKey: "NP2A." + key) == nil ? fallback : defaults.bool(forKey: "NP2A." + key)
        }
        func double(_ key: String, _ fallback: Double) -> Double {
            defaults.object(forKey: "NP2A." + key) == nil ? fallback : defaults.double(forKey: "NP2A." + key)
        }
        filter = string("filter").flatMap(ScreenFilter.init(rawValue:)) ?? .sharpBilinear
        aspect = string("aspect").flatMap(AspectMode.init(rawValue:)) ?? .squarePixels
        integerScalingInFullScreen = bool("integerScalingInFullScreen", false)
        volume = double("volume", 0.8)
        isMuted = bool("muted", false)
        pauseWhenInactive = bool("pauseWhenInactive", false)
        pauseWhenMinimized = bool("pauseWhenMinimized", true)
        keyboardLayout = string("keyboardLayout").flatMap(LayoutPreference.init(rawValue:)) ?? .automatic
        conversionKeys = string("conversionKeys").flatMap(ConversionKeyMapping.init(rawValue:)) ?? .none
        mouseSpeed = double("mouseSpeed", 1.0)
        clickToCapture = bool("clickToCapture", true)
        gamepadMode = string("gamepadMode").flatMap(GamepadMode.init(rawValue:)) ?? .joystick
        remountFloppies = bool("remountFloppies", true)
        showsStatusBar = bool("showsStatusBar", true)
    }

    private func save(_ value: Any, _ key: String) {
        defaults.set(value, forKey: "NP2A." + key)
    }

    /// The physical layout to use.
    var effectiveLayout: KeyboardLayoutType {
        switch keyboardLayout {
        case .automatic: MacKeyboardLayout.current()
        case .jis: .jis
        case .ansi: .ansi
        case .iso: .iso
        }
    }
}
