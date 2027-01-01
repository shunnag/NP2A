//
// InputController.swift: keyboard, mouse and capture state of the screen.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Observation

/// What the scroll wheel does over the screen: NP2kai for Windows' Device >
/// Mouse > Wheel menus (WHEELACT, and WHEELAC2 with Control or Shift held;
/// WM_MOUSEWHEEL in windows/np2.cpp).
public enum WheelAction: String, CaseIterable, Sendable, Identifiable {
    case none
    /// Turns NP2A's volume up or down.
    case volume
    /// Makes the mouse faster or slower.
    case mouseSpeed
    /// Types the up and down arrow keys.
    case cursorKeys
    /// Types ROLL DOWN (wheel up) and ROLL UP (wheel down).
    case rollKeys

    public var id: String { rawValue }
}

/// Input state shared by the screen view (which receives the host events)
/// and the app (menus, settings, focus changes).
@MainActor
@Observable
public final class InputController {
    @ObservationIgnored public let keyboard: KeyboardController

    /// Mouse movement multiplier while captured.
    public var mouseSpeed: Double = 1.0
    /// A click on the screen captures the mouse.
    public var clickToCapture = false {
        didSet { if oldValue != clickToCapture { refreshTracking() } }
    }
    /// With click capture off, use the guest's NP21/W mouse driver.
    public var seamlessMouse = false {
        didSet { if oldValue != seamlessMouse { refreshTracking() } }
    }
    public var usesSeamlessMouse: Bool { seamlessMouse && !clickToCapture && !isMouseCaptured }
    /// The mouse is captured: the host cursor is hidden and its movement
    /// goes to the PC-98 bus mouse.
    public private(set) var isMouseCaptured = false

    /// What the scroll wheel does, and with Control or Shift held.
    public var wheelAction = WheelAction.none
    public var modifiedWheelAction = WheelAction.none
    /// Called for the volume and mouse speed wheel actions with the number
    /// of wheel steps (positive: away from the user).
    @ObservationIgnored public var wheelAdjustHandler: ((WheelAction, Int) -> Void)?
    @ObservationIgnored private var wheelResidual = 0.0

    /// Called when F12 is set to a No Wait choice and pressed or released;
    /// the app sets the speed.
    @ObservationIgnored public var noWaitHandler: ((NoWaitChange) -> Void)?

    /// A key destined for the guest or a click inside the display.
    /// Pointer tracking and focus changes alone leave fast forward active.
    @ObservationIgnored public var interactionHandler: (() -> Void)? {
        didSet { keyboard.beforePress = interactionHandler }
    }

    /// Applies a capture change on the platform view; returns success.
    @ObservationIgnored var captureHandler: ((Bool) -> Bool)?
    @ObservationIgnored var trackingChanged: (() -> Void)?
    @ObservationIgnored var restorePointer: (() -> Void)?
    @ObservationIgnored private(set) var pointingAtGuest = false
    @ObservationIgnored private var residual = (x: 0.0, y: 0.0)
    @ObservationIgnored private var buttons = (left: false, right: false)

    public init(mapping: KeyMapping = KeyMapping(layout: .ansi), keyboard: KeyboardController? = nil) {
        self.keyboard = keyboard ?? KeyboardController(mapping: mapping)
    }

    /// Captures or releases the mouse (needs a screen view on screen).
    public func setMouseCaptured(_ captured: Bool) {
        guard captured != isMouseCaptured else { return }
        if captured {
            leaveGuestImage()
            guard let captureHandler, captureHandler(true) else { return }
            residual = (0, 0)
            isMouseCaptured = true
        } else {
            _ = captureHandler?(false)
            isMouseCaptured = false
            setMouseButtons(left: false, right: false)
        }
        refreshTracking()
    }

    private func refreshTracking() {
        if !usesSeamlessMouse { leaveGuestImage() }
        trackingChanged?()
    }

    public func toggleMouseCapture() {
        setMouseCaptured(!isMouseCaptured)
    }

    // Use the binding at key-down even if the settings change before key-up.
    @ObservationIgnored private var heldF12Action: F12Key?

    /// Returns true if an F12 action consumed this event. Otherwise the
    /// keyboard controller handles it using its own record of held keys.
    public func f12(pressed: Bool) -> Bool {
        let action: F12Key
        if pressed {
            guard heldF12Action == nil else { return true }
            action = keyboard.mapping.f12
            guard action.pc98Code == nil else { return false }
            heldF12Action = action
        } else {
            guard let heldF12Action else { return false }
            action = heldF12Action
            self.heldF12Action = nil
        }
        if pressed && action == .mouseCapture { toggleMouseCapture() }
        if let change = action.noWaitChange(pressed: pressed) {
            noWaitHandler?(change)
        }
        return true
    }

    /// Call when the screen loses keyboard focus or the app deactivates:
    /// releases keys, buttons and the mouse.
    public func focusLost() {
        _ = f12(pressed: false)
        keyboard.releaseAll()
        leaveGuestImage()
        setMouseCaptured(false)
        setMouseButtons(left: false, right: false)
    }

    func pointAtGuest(_ point: (x: UInt16, y: UInt16)) {
        guard usesSeamlessMouse else { return }
        pointingAtGuest = true
        EmulatorCore.mousePosition(point)
    }

    func leaveGuestImage() {
        guard pointingAtGuest else { return }
        pointingAtGuest = false
        EmulatorCore.mousePosition(nil)
        setMouseButtons(left: false, right: false)
        restorePointer?()
    }

    /// Relative host mouse movement (points; y grows downwards).
    func mouseMoved(dx: Double, dy: Double) {
        guard isMouseCaptured else { return }
        residual.x += dx * mouseSpeed
        residual.y += dy * mouseSpeed
        let ix = residual.x.rounded(.towardZero)
        let iy = residual.y.rounded(.towardZero)
        residual.x -= ix
        residual.y -= iy
        if ix != 0 || iy != 0 {
            EmulatorCore.mouseMove(dx: Int32(clamping: Int(ix)), dy: Int32(clamping: Int(iy)))
        }
    }

    /// Scroll wheel movement over the screen, in lines (positive: away
    /// from the user); precise deltas (trackpads) count ten points a line.
    public func scrollWheel(delta: Double, precise: Bool, modified: Bool) {
        let action = modified ? modifiedWheelAction : wheelAction
        guard action != .none else {
            wheelResidual = 0
            return
        }
        wheelResidual += precise ? delta / 10 : delta
        let steps = Int(wheelResidual.rounded(.towardZero))
        guard steps != 0 else { return }
        wheelResidual -= Double(steps)
        let keys = Self.wheelKeys(action, steps: steps)
        if keys.isEmpty {
            wheelAdjustHandler?(action, steps)
        } else {
            let keyboard = keyboard
            Task {
                for code in keys {
                    await keyboard.tap(code, holdFor: .milliseconds(30))
                }
            }
        }
    }

    /// The keys a wheel action types for a number of wheel steps (one key a
    /// step, as NP2kai for Windows types one a wheel notch; at most eight at
    /// once).
    public nonisolated static func wheelKeys(_ action: WheelAction, steps: Int) -> [UInt8] {
        let code: UInt8? = switch action {
        case .cursorKeys: steps > 0 ? PC98Key.up : PC98Key.down
        case .rollKeys: steps > 0 ? PC98Key.rollDown : PC98Key.rollUp
        case .none, .volume, .mouseSpeed: nil
        }
        guard let code, steps != 0 else { return [] }
        return Array(repeating: code, count: min(abs(steps), 8))
    }

    func setMouseButtons(left: Bool, right: Bool) {
        guard left != buttons.left || right != buttons.right else { return }
        buttons = (left, right)
        EmulatorCore.mouseButtons(left: left, right: right)
    }

    var leftButton: Bool { buttons.left }
    var rightButton: Bool { buttons.right }
}
