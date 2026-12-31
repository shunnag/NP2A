//
// GamepadInput.swift: game controllers to the PC-98 joystick port or keys.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import GameController

/// What a game controller drives.
public enum GamepadMode: String, CaseIterable, Sendable, Codable {
    /// Nothing.
    case off
    /// The joystick port of the sound board (PC-9801-26/86 style).
    case joystick
    /// Keys: directions are the cursor keys, A is Space, B is Return,
    /// X is Escape, Y is Shift.
    case keys
}

/// What the face buttons of a game controller press on the PC-98 joystick,
/// one byte a button as NP2kai for Windows keeps it (Joy1_btn, read by
/// joymng.cpp): bit 0 is trigger 1, bit 1 trigger 2, and bit 2 makes them
/// the core's rapid-fire triggers. Stored as Windows writes it, "01 02 05 06".
public struct GamepadButtonMapping: Sendable, Hashable, RawRepresentable {
    /// The face buttons (Windows: buttons 1 to 4).
    public enum Button: Int, CaseIterable, Sendable {
        case a, b, x, y
    }

    /// What a button presses.
    public struct Action: OptionSet, Sendable, Hashable {
        public let rawValue: UInt8
        public init(rawValue: UInt8) { self.rawValue = rawValue }

        public static let trigger1 = Action(rawValue: 1)
        public static let trigger2 = Action(rawValue: 2)
        public static let rapidFire = Action(rawValue: 4)
    }

    private var actions: [Action]

    /// NP2A's mapping before it could be changed: A and B are triggers 1
    /// and 2, X and Y the same with rapid fire. (NP2kai for Windows starts
    /// with 1, 2, 2, 1: no rapid fire.)
    public static let standard = GamepadButtonMapping(a: [.trigger1], b: [.trigger2],
                                                      x: [.trigger1, .rapidFire], y: [.trigger2, .rapidFire])

    public init(a: Action, b: Action, x: Action, y: Action) {
        actions = [a, b, x, y]
    }

    public subscript(button: Button) -> Action {
        get { actions[button.rawValue] }
        set { actions[button.rawValue] = Action(rawValue: newValue.rawValue & 7) }
    }

    public var rawValue: String {
        actions.map { String(format: "%02x", $0.rawValue) }.joined(separator: " ")
    }

    /// Four hexadecimal bytes of 0 to 7, as Windows writes Joy1_btn.
    public init?(rawValue: String) {
        let bytes = rawValue.split(separator: " ").map { UInt8($0, radix: 16) }
        guard bytes.count == 4, bytes.allSatisfy({ ($0 ?? 8) <= 7 }) else { return nil }
        actions = bytes.map { Action(rawValue: $0!) }
    }

    /// The joystick buttons the pressed face buttons make.
    public func joystickButtons(pressed: Set<Button>) -> JoystickButtons {
        var buttons = JoystickButtons()
        for button in pressed {
            let action = self[button]
            let rapid = action.contains(.rapidFire)
            if action.contains(.trigger1) { buttons.insert(rapid ? .rapid1 : .button1) }
            if action.contains(.trigger2) { buttons.insert(rapid ? .rapid2 : .button2) }
        }
        return buttons
    }
}

/// Reads the current game controller and drives the PC-98 joystick port
/// (default) or keys. The left stick, and the D-pad unless usesDPad is off,
/// are the directions; the face buttons press what mapping says (in keys
/// mode they keep the standard mapping, whose triggers are keys).
@MainActor
public final class GamepadInput {
    public var mode: GamepadMode {
        didSet {
            guard mode != oldValue else { return }
            reset()
            if let attachedPad { update(attachedPad) }
        }
    }
    /// Stick dead zone (0...1).
    public var deadZone: Float = 0.4
    /// What the face buttons press on the joystick port.
    public var mapping = GamepadButtonMapping.standard
    /// The D-pad moves the joystick too (NP2kai for Windows: Joy1POVC).
    public var usesDPad = true

    public private(set) var controllerName: String?
    private var observers: [any NSObjectProtocol] = []
    private weak var attachedPad: GCExtendedGamepad?
    private var heldKeys = Set<UInt8>()

    public init(mode: GamepadMode = .joystick) {
        self.mode = mode
    }

    public func start() {
        let center = NotificationCenter.default
        for name in [Notification.Name.GCControllerDidBecomeCurrent, .GCControllerDidConnect, .GCControllerDidDisconnect] {
            observers.append(center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.attach() }
            })
        }
        attach()
    }

    public func stop() {
        for observer in observers {
            NotificationCenter.default.removeObserver(observer)
        }
        observers.removeAll()
        attachedPad?.valueChangedHandler = nil
        attachedPad = nil
        reset()
    }

    /// The buttons for a gamepad state (pure, for tests).
    public nonisolated static func buttons(up: Bool, down: Bool, left: Bool, right: Bool,
                                           a: Bool, b: Bool, x: Bool, y: Bool,
                                           mapping: GamepadButtonMapping = .standard) -> JoystickButtons {
        var buttons = JoystickButtons()
        if up && !down { buttons.insert(.up) }
        if down && !up { buttons.insert(.down) }
        if left && !right { buttons.insert(.left) }
        if right && !left { buttons.insert(.right) }
        var pressed = Set<GamepadButtonMapping.Button>()
        if a { pressed.insert(.a) }
        if b { pressed.insert(.b) }
        if x { pressed.insert(.x) }
        if y { pressed.insert(.y) }
        buttons.formUnion(mapping.joystickButtons(pressed: pressed))
        return buttons
    }

    /// Keys for a joystick state in .keys mode.
    public nonisolated static func keys(for buttons: JoystickButtons) -> Set<UInt8> {
        var keys = Set<UInt8>()
        if buttons.contains(.up) { keys.insert(PC98Key.up) }
        if buttons.contains(.down) { keys.insert(PC98Key.down) }
        if buttons.contains(.left) { keys.insert(PC98Key.left) }
        if buttons.contains(.right) { keys.insert(PC98Key.right) }
        if buttons.contains(.button1) { keys.insert(PC98Key.space) }
        if buttons.contains(.button2) { keys.insert(PC98Key.enter) }
        if buttons.contains(.rapid1) { keys.insert(PC98Key.escape) }
        if buttons.contains(.rapid2) { keys.insert(PC98Key.shift) }
        return keys
    }

    private func attach() {
        attachedPad?.valueChangedHandler = nil
        let controller = GCController.current ?? GCController.controllers().first
        controllerName = controller?.vendorName
        attachedPad = controller?.extendedGamepad
        guard let gamepad = attachedPad else {
            reset()
            return
        }
        gamepad.valueChangedHandler = { [weak self] pad, _ in
            MainActor.assumeIsolated {
                if self?.attachedPad === pad { self?.update(pad) }
            }
        }
        update(gamepad)
    }

    // NPJOY supplies continuous axes. Keep the digital threshold and
    // rapid-fire mapping specific to the PC-98 sound board and key modes.
    nonisolated static func axis(_ position: Float, minus: Bool, plus: Bool) -> UInt16 {
        if minus != plus { return minus ? 0 : .max }
        guard position.isFinite else { return 0x8000 }
        return UInt16(((min(1, max(-1, position)) + 1) * 32767.5).rounded())
    }

    private func update(_ pad: GCExtendedGamepad) {
        let stick = pad.leftThumbstick
        let dpad = usesDPad
        let buttons = Self.buttons(
            up: (dpad && pad.dpad.up.isPressed) || stick.yAxis.value > deadZone,
            down: (dpad && pad.dpad.down.isPressed) || stick.yAxis.value < -deadZone,
            left: (dpad && pad.dpad.left.isPressed) || stick.xAxis.value < -deadZone,
            right: (dpad && pad.dpad.right.isPressed) || stick.xAxis.value > deadZone,
            a: pad.buttonA.isPressed, b: pad.buttonB.isPressed,
            x: pad.buttonX.isPressed, y: pad.buttonY.isPressed,
            mapping: mode == .keys ? .standard : mapping)
        switch mode {
        case .off:
            break
        case .joystick:
            let x = Self.axis(stick.xAxis.value, minus: dpad && pad.dpad.left.isPressed,
                              plus: dpad && pad.dpad.right.isPressed)
            let y = Self.axis(-stick.yAxis.value, minus: dpad && pad.dpad.up.isPressed,
                              plus: dpad && pad.dpad.down.isPressed)
            let face: UInt8 = (pad.buttonA.isPressed ? 1 : 0) | (pad.buttonB.isPressed ? 2 : 0)
                | (pad.buttonX.isPressed ? 4 : 0) | (pad.buttonY.isPressed ? 8 : 0)
            EmulatorCore.sampleJoystick(buttons: buttons, x: x, y: y, face: face)
        case .keys:
            let keys = Self.keys(for: buttons)
            for code in heldKeys.subtracting(keys) { EmulatorCore.keyUp(code) }
            for code in keys.subtracting(heldKeys) { EmulatorCore.keyDown(code) }
            heldKeys = keys
        }
    }

    private func reset() {
        for code in heldKeys { EmulatorCore.keyUp(code) }
        heldKeys.removeAll()
        EmulatorCore.setJoystick(connected: false, buttons: [])
    }
}
