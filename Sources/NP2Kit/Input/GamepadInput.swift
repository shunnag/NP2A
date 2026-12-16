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

/// Reads the current game controller and drives the PC-98 joystick port
/// (default) or keys. Default mapping: D-pad and left stick are the
/// directions, A is trigger 1, B is trigger 2, X and Y are triggers 1 and 2
/// with the core's rapid fire.
@MainActor
public final class GamepadInput {
    public var mode: GamepadMode {
        didSet { if mode != oldValue { reset() } }
    }
    /// Stick dead zone (0...1).
    public var deadZone: Float = 0.4

    public private(set) var controllerName: String?
    private var observers: [any NSObjectProtocol] = []
    private var lastButtons = JoystickButtons()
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
        GCController.current?.extendedGamepad?.valueChangedHandler = nil
        reset()
    }

    /// The buttons for a gamepad state (pure, for tests).
    public nonisolated static func buttons(up: Bool, down: Bool, left: Bool, right: Bool,
                               a: Bool, b: Bool, x: Bool, y: Bool) -> JoystickButtons {
        var buttons = JoystickButtons()
        if up && !down { buttons.insert(.up) }
        if down && !up { buttons.insert(.down) }
        if left && !right { buttons.insert(.left) }
        if right && !left { buttons.insert(.right) }
        if a { buttons.insert(.button1) }
        if b { buttons.insert(.button2) }
        if x { buttons.insert(.rapid1) }
        if y { buttons.insert(.rapid2) }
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
        let controller = GCController.current ?? GCController.controllers().first
        controllerName = controller?.vendorName
        guard let gamepad = controller?.extendedGamepad else {
            reset()
            return
        }
        gamepad.valueChangedHandler = { [weak self] pad, _ in
            MainActor.assumeIsolated {
                self?.update(pad)
            }
        }
        update(gamepad)
    }

    private func update(_ pad: GCExtendedGamepad) {
        let stick = pad.leftThumbstick
        let buttons = Self.buttons(
            up: pad.dpad.up.isPressed || stick.yAxis.value > deadZone,
            down: pad.dpad.down.isPressed || stick.yAxis.value < -deadZone,
            left: pad.dpad.left.isPressed || stick.xAxis.value < -deadZone,
            right: pad.dpad.right.isPressed || stick.xAxis.value > deadZone,
            a: pad.buttonA.isPressed, b: pad.buttonB.isPressed,
            x: pad.buttonX.isPressed, y: pad.buttonY.isPressed)
        apply(buttons)
    }

    private func apply(_ buttons: JoystickButtons) {
        switch mode {
        case .off:
            break
        case .joystick:
            if buttons != lastButtons {
                EmulatorCore.setJoystick(connected: true, buttons: buttons)
            }
        case .keys:
            let keys = Self.keys(for: buttons)
            for code in heldKeys.subtracting(keys) { EmulatorCore.keyUp(code) }
            for code in keys.subtracting(heldKeys) { EmulatorCore.keyDown(code) }
            heldKeys = keys
        }
        lastButtons = buttons
    }

    private func reset() {
        for code in heldKeys { EmulatorCore.keyUp(code) }
        heldKeys.removeAll()
        lastButtons = []
        EmulatorCore.setJoystick(connected: mode == .joystick && GCController.current != nil, buttons: [])
    }
}
