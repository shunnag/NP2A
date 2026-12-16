//
// InputController.swift: keyboard, mouse and capture state of the screen.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Observation

/// Input state shared by the screen view (which receives the host events)
/// and the app (menus, settings, focus changes).
@MainActor
@Observable
public final class InputController {
    @ObservationIgnored public let keyboard: KeyboardController

    /// Mouse movement multiplier while captured.
    public var mouseSpeed: Double = 1.0
    /// A click on the screen captures the mouse.
    public var clickToCapture = false
    /// The mouse is captured: the host cursor is hidden and its movement
    /// goes to the PC-98 bus mouse.
    public private(set) var isMouseCaptured = false

    /// Applies a capture change on the platform view; returns success.
    @ObservationIgnored var captureHandler: ((Bool) -> Bool)?
    @ObservationIgnored private var residual = (x: 0.0, y: 0.0)
    @ObservationIgnored private var buttons = (left: false, right: false)

    public init(mapping: KeyMapping = KeyMapping(layout: .ansi), keyboard: KeyboardController? = nil) {
        self.keyboard = keyboard ?? KeyboardController(mapping: mapping)
    }

    /// Captures or releases the mouse (needs a screen view on screen).
    public func setMouseCaptured(_ captured: Bool) {
        guard captured != isMouseCaptured else { return }
        if captured {
            guard let captureHandler, captureHandler(true) else { return }
            residual = (0, 0)
            isMouseCaptured = true
        } else {
            _ = captureHandler?(false)
            isMouseCaptured = false
            setMouseButtons(left: false, right: false)
        }
    }

    public func toggleMouseCapture() {
        setMouseCaptured(!isMouseCaptured)
    }

    /// Call when the screen loses keyboard focus or the app deactivates:
    /// releases keys, buttons and the mouse.
    public func focusLost() {
        keyboard.releaseAll()
        setMouseCaptured(false)
        setMouseButtons(left: false, right: false)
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

    func setMouseButtons(left: Bool, right: Bool) {
        guard left != buttons.left || right != buttons.right else { return }
        buttons = (left, right)
        EmulatorCore.mouseButtons(left: left, right: right)
    }

    var leftButton: Bool { buttons.left }
    var rightButton: Bool { buttons.right }
}
