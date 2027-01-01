//
// KeyboardController.swift: host key events to PC-98 key presses.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Observation

/// Turns host key events (as HID usages) into PC-98 key presses and keeps
/// track of what is held, so that everything can be released when the
/// window loses focus.
///
/// The PC-98's CAPS and カナ keys latch mechanically: the keyboard reports
/// them down while the lock is on. Caps Lock mirrors the host's Caps Lock
/// state; カナ is a toggle (menu command, or the 英数/かな keys when
/// `kanaKeysToggleKana` is set). Releasing all keys keeps the locks.
/// The locks are observable (menus show the カナ lock's state).
@MainActor
@Observable
public final class KeyboardController {
    /// Receives (PC-98 code, pressed).
    public typealias Sink = @MainActor (UInt8, Bool) -> Void

    @ObservationIgnored public var mapping: KeyMapping
    public private(set) var capsLock = false
    public private(set) var kanaLock = false

    @ObservationIgnored private var held: [UInt16: UInt8] = [:]
    @ObservationIgnored private var gamepadKeys = Set<UInt8>()
    @ObservationIgnored private var pressCount: [UInt8: Int] = [:]
    @ObservationIgnored private var releaseGeneration: UInt64 = 0
    private let sink: Sink
    @ObservationIgnored var beforePress: (() -> Void)?

    /// The default sink sends to the core (any thread is fine for input).
    public init(mapping: KeyMapping, sink: Sink? = nil) {
        self.mapping = mapping
        self.sink = sink ?? { code, down in
            if down { EmulatorCore.keyDown(code) } else { EmulatorCore.keyUp(code) }
        }
    }

    /// PC-98 codes held by the keyboard, gamepad, scripts or Send Key.
    public var heldCodes: Set<UInt8> { Set(pressCount.keys) }

    /// A host key went down. Returns false when the key has no PC-98
    /// counterpart (so the caller may pass the event on).
    @discardableResult
    public func keyDown(hidUsage usage: UInt16) -> Bool {
        if usage == HIDUsage.capsLock {
            // Caps Lock is reported through setCapsLock.
            return true
        }
        guard let code = mapping.pc98Code(forHIDUsage: usage) else { return false }
        guard held[usage] == nil else { return true }  // auto-repeat
        held[usage] = code
        press(code)
        return true
    }

    /// A host key went up.
    @discardableResult
    public func keyUp(hidUsage usage: UInt16) -> Bool {
        if usage == HIDUsage.capsLock { return true }
        guard let code = held.removeValue(forKey: usage) else {
            return mapping.pc98Code(forHIDUsage: usage) != nil
        }
        release(code)
        return true
    }

    /// Gamepad buttons can overlap host keys and Send Key chords. Keep
    /// their contribution separate so a late release after focus loss
    /// cannot release a new press of the same key.
    func setGamepadKeys(_ keys: Set<UInt8>) {
        let previous = gamepadKeys
        gamepadKeys = keys
        for code in previous.subtracting(keys) { release(code) }
        for code in keys.subtracting(previous) { press(code) }
    }

    /// Presses a PC-98 key that has no host key (scripts, Send Key). Counts
    /// like a host key, so releaseAll() releases it too.
    public func pressCode(_ code: UInt8) {
        press(code)
    }

    /// Releases a key pressed with pressCode(_:).
    public func releaseCode(_ code: UInt8) {
        release(code)
    }

    /// Mirrors the host's Caps Lock state.
    public func setCapsLock(_ on: Bool) {
        guard on != capsLock else { return }
        capsLock = on
        sink(PC98Key.capsLock, on)
    }

    /// Sets the カナ lock.
    public func setKanaLock(_ on: Bool) {
        guard on != kanaLock else { return }
        kanaLock = on
        sink(PC98Key.kana, on)
    }

    public func toggleKanaLock() {
        setKanaLock(!kanaLock)
    }

    /// Releases every held key (not the locks): call when the view loses
    /// focus, the window resigns key or the app deactivates.
    public func releaseAll() {
        releaseGeneration &+= 1
        let codes = pressCount.keys.sorted()
        held.removeAll()
        gamepadKeys.removeAll()
        pressCount.removeAll()
        for code in codes {
            sink(code, false)
        }
    }

    /// Sends one key stroke: press and release (Send Key menu). The release
    /// is delayed by the caller-supplied duration so that the guest sees it.
    public func tap(_ code: UInt8, modifiers: [UInt8] = [], holdFor duration: Duration = .milliseconds(80)) async {
        // A physically held modifier must stay down after the chord. If the
        // app lost focus in between, releaseAll already retired these presses
        // and a new physical key down may now own the very same scan code.
        let generation = releaseGeneration
        for modifier in modifiers { press(modifier) }
        press(code)
        try? await Task.sleep(for: duration)
        guard generation == releaseGeneration else { return }
        release(code)
        for modifier in modifiers.reversed() { release(modifier) }
    }

    private func press(_ code: UInt8) {
        let count = pressCount[code, default: 0]
        pressCount[code] = count + 1
        if count == 0 {
            beforePress?()
            sink(code, true)
        }
    }

    private func release(_ code: UInt8) {
        guard let count = pressCount[code] else { return }
        if count <= 1 {
            pressCount.removeValue(forKey: code)
            sink(code, false)
        } else {
            pressCount[code] = count - 1
        }
    }
}

/// Keys offered by the Send Key menu (keys most host keyboards lack). The
/// names are PC-98 key legends and stay untranslated.
public struct SendableKey: Sendable, Hashable, Identifiable {
    public var name: String
    public var code: UInt8
    public var modifiers: [UInt8]
    public var id: String { name }

    public init(_ name: String, _ code: UInt8, modifiers: [UInt8] = []) {
        self.name = name
        self.code = code
        self.modifiers = modifiers
    }

    public static let all: [SendableKey] = [
        SendableKey("STOP", PC98Key.stop),
        SendableKey("COPY", PC98Key.copy),
        SendableKey("HELP", PC98Key.help),
        SendableKey("HOME CLR", PC98Key.homeClear),
        SendableKey("ROLL UP", PC98Key.rollUp),
        SendableKey("ROLL DOWN", PC98Key.rollDown),
        SendableKey("INS", PC98Key.insert),
        SendableKey("DEL", PC98Key.delete),
        SendableKey("XFER", PC98Key.xfer),
        SendableKey("NFER", PC98Key.nfer),
        SendableKey("vf1", PC98Key.vf1),
        SendableKey("vf2", PC98Key.vf2),
        SendableKey("vf3", PC98Key.vf3),
        SendableKey("vf4", PC98Key.vf4),
        SendableKey("vf5", PC98Key.vf5),
        SendableKey("¥", PC98Key.yen),
        // The ろ key types “_” only with SHIFT (the BIOS's key table; the
        // Windows version's paste presses SHIFT for it too).
        SendableKey("_", PC98Key.underscore, modifiers: [PC98Key.shift]),
        SendableKey("CTRL+XFER", PC98Key.xfer, modifiers: [PC98Key.control]),
        SendableKey("SHIFT+STOP", PC98Key.stop, modifiers: [PC98Key.shift]),
        SendableKey("CTRL+STOP", PC98Key.stop, modifiers: [PC98Key.control]),
        // NP2kai for Windows: Device > Keyboard > Send Ctrl+Alt+Del, which
        // presses GRPH, CTRL and DEL (windows/np2.cpp).
        SendableKey("CTRL+GRPH+DEL", PC98Key.delete, modifiers: [PC98Key.graph, PC98Key.control]),
        SendableKey("CTRL+SHIFT+ESC", PC98Key.escape, modifiers: [PC98Key.control, PC98Key.shift]),
        SendableKey("GRPH", PC98Key.graph),
    ]
}
