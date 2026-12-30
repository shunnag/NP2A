//
// ScreenView+AppKit.swift: the macOS screen view (key and mouse events).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if os(macOS)
import AppKit
import Carbon.HIToolbox
import MetalKit
import SwiftUI

struct PlatformScreenView: NSViewRepresentable {
    let renderer: MetalScreenRenderer
    let input: InputController
    let accessibilityName: String

    func makeNSView(context: Context) -> EmulatorMTKView {
        let view = EmulatorMTKView(frame: .zero, device: renderer.device)
        renderer.configure(view, automaticRefresh: false)
        view.input = input
        // An NSView is no accessibility element by itself: the picture is
        // one image element.
        view.setAccessibilityElement(true)
        view.setAccessibilityRole(.image)
        view.setAccessibilityLabel(accessibilityName)
        return view
    }

    func updateNSView(_ view: EmulatorMTKView, context: Context) {
        view.input = input
        if view.accessibilityLabel() != accessibilityName {
            view.setAccessibilityLabel(accessibilityName)
        }
        if view.delegate !== renderer {
            renderer.configure(view, automaticRefresh: false)
        }
    }

    static func dismantleNSView(_ view: EmulatorMTKView, coordinator: ()) {
        view.stopRefresh()
        view.delegate = nil
        view.input?.focusLost()
        view.input = nil
    }
}

/// Detects the physical layout of the keyboard last used.
public enum MacKeyboardLayout {
    public static func current() -> KeyboardLayoutType {
        switch Int(KBGetLayoutType(Int16(LMGetKbdType()))) {
        case kKeyboardJIS: .jis
        case kKeyboardISO: .iso
        default: .ansi
        }
    }
}

/// MTKView that takes keyboard focus and turns NSEvents into PC-98 input.
final class EmulatorMTKView: MTKView {
    weak var input: InputController? {
        didSet {
            guard oldValue !== input else { return }
            oldValue?.leaveGuestImage()
            oldValue?.captureHandler = nil
            oldValue?.trackingChanged = nil
            oldValue?.restorePointer = nil
            input?.captureHandler = { [weak self] captured in
                self?.applyCapture(captured) ?? false
            }
            input?.trackingChanged = { [weak self] in self?.updateMouseTracking() }
            input?.restorePointer = { [weak self] in self?.restoreHostPointer() }
            updateMouseTracking()
        }
    }

    private var captured = false
    private var seamlessArea: NSTrackingArea?
    private var hidesHostPointer = false
    private var observers: [any NSObjectProtocol] = []
    private var refreshLink: CADisplayLink?

    // In the SwiftUI window, MetalKit's automatic loop can remain idle
    // even after the view has a visible window and a valid drawable size.
    // Drive this view in MTKView's explicit drawing mode on its own screen.
    fileprivate func stopRefresh() {
        refreshLink?.invalidate()
        refreshLink = nil
    }

    @objc private func refreshScreen(_ link: CADisplayLink) {
        guard link === refreshLink, let window, window.isVisible, !window.isMiniaturized,
              !isHiddenOrHasHiddenAncestor, drawableSize.width > 0, drawableSize.height > 0 else { return }
        draw()
    }

    override var acceptsFirstResponder: Bool { true }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func becomeFirstResponder() -> Bool {
        let accepted = super.becomeFirstResponder()
        if accepted {
            input?.keyboard.setCapsLock(NSEvent.modifierFlags.contains(.capsLock))
        }
        return accepted
    }

    override func resignFirstResponder() -> Bool {
        input?.focusLost()
        return super.resignFirstResponder()
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        stopRefresh()
        for observer in observers {
            NotificationCenter.default.removeObserver(observer)
        }
        observers.removeAll()
        guard let window else {
            input?.focusLost()
            return
        }
        if isPaused, let renderer = delegate as? MetalScreenRenderer {
            let link = displayLink(target: self, selector: #selector(refreshScreen(_:)))
            let rate = Float(MetalScreenRenderer.preferredFramesPerSecond)
            link.preferredFrameRateRange = CAFrameRateRange(minimum: 30, maximum: rate, preferred: rate)
            refreshLink = link
            link.add(to: .main, forMode: .common)
            renderer.resetWindowPresentation()
        }
        window.makeFirstResponder(self)
        let center = NotificationCenter.default
        observers.append(center.addObserver(forName: NSWindow.didChangeOcclusionStateNotification,
                                            object: window, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self, self.window?.occlusionState.contains(.visible) == true else { return }
                (self.delegate as? MetalScreenRenderer)?.resetWindowPresentation()
            }
        })
        observers.append(center.addObserver(forName: NSWindow.didResignKeyNotification, object: window, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.input?.focusLost() }
        })
        observers.append(center.addObserver(forName: NSApplication.didResignActiveNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.input?.focusLost() }
        })
    }

    // MARK: Keyboard

    private var layout: KeyboardLayoutType { input?.keyboard.mapping.layout ?? .ansi }

    override func keyDown(with event: NSEvent) {
        guard let input else { return }
        if event.modifierFlags.contains(.command), input.keyboard.mapping.conversionKeys != .commandKeys {
            // Unhandled Command shortcuts are not PC-98 input.
            return
        }
        guard let usage = MacVirtualKeyCodes.hidUsage(forKeyCode: event.keyCode, layout: layout) else { return }
        if usage == HIDUsage.f12, input.keyboard.mapping.f12.pc98Code == nil {
            // An action (mouse capture, No Wait), not a PC-98 key.
            if !event.isARepeat {
                _ = input.f12(pressed: true)
            }
            return
        }
        input.keyboard.keyDown(hidUsage: usage)
    }

    override func keyUp(with event: NSEvent) {
        guard let input,
              let usage = MacVirtualKeyCodes.hidUsage(forKeyCode: event.keyCode, layout: layout) else { return }
        if usage == HIDUsage.f12, input.keyboard.mapping.f12.pc98Code == nil {
            _ = input.f12(pressed: false)
            return
        }
        input.keyboard.keyUp(hidUsage: usage)
    }

    override func flagsChanged(with event: NSEvent) {
        guard let input else { return }
        let keyCode = event.keyCode
        if keyCode == MacVirtualKeyCodes.capsLockKeyCode {
            input.keyboard.setCapsLock(event.modifierFlags.contains(.capsLock))
            return
        }
        guard let usage = MacVirtualKeyCodes.hidUsage(forKeyCode: keyCode, layout: layout),
              let mask = Self.deviceMask[keyCode] else { return }
        let down = event.modifierFlags.rawValue & mask != 0
        if down {
            input.keyboard.keyDown(hidUsage: usage)
        } else {
            input.keyboard.keyUp(hidUsage: usage)
        }
    }

    /// Device-dependent modifier bits (IOLLEvent.h NX_DEVICE*KEYMASK), which
    /// tell the left and right keys apart.
    private static let deviceMask: [UInt16: UInt] = [
        0x3b: 0x0000_0001, // left Control
        0x38: 0x0000_0002, // left Shift
        0x3c: 0x0000_0004, // right Shift
        0x37: 0x0000_0008, // left Command
        0x36: 0x0000_0010, // right Command
        0x3a: 0x0000_0020, // left Option
        0x3d: 0x0000_0040, // right Option
        0x3e: 0x0000_2000, // right Control
    ]

    // MARK: Mouse

    private func updateMouseTracking() {
        if input?.usesSeamlessMouse == true {
            guard seamlessArea == nil else { return }
            let area = NSTrackingArea(rect: .zero, options: [.inVisibleRect, .activeInKeyWindow,
                                      .mouseEnteredAndExited, .mouseMoved, .enabledDuringMouseDrag],
                                      owner: self)
            addTrackingArea(area)
            seamlessArea = area
        } else if let area = seamlessArea {
            removeTrackingArea(area)
            seamlessArea = nil
        }
    }

    private func restoreHostPointer() {
        if hidesHostPointer {
            NSCursor.setHiddenUntilMouseMoves(false)
            hidesHostPointer = false
        }
    }

    @discardableResult
    private func absoluteMove(_ event: NSEvent) -> Bool {
        guard let input, input.usesSeamlessMouse else { return false }
        guard let window, window.isKeyWindow, NSApp.isActive, window.firstResponder === self,
              let renderer = delegate as? MetalScreenRenderer,
              let point = ScreenGeometry.mousePosition(convert(event.locationInWindow, from: nil),
                  bounds: bounds, flipped: isFlipped, drawable: drawableSize,
                  viewport: renderer.viewport(in: drawableSize)) else {
            input.leaveGuestImage()
            return false
        }
        // Never hide a working Mac cursor for a guest without the driver.
        if input.pointingAtGuest && EmulatorCore.mousePositionUsed {
            NSCursor.setHiddenUntilMouseMoves(true)
            hidesHostPointer = true
        } else {
            restoreHostPointer()
        }
        input.pointAtGuest(point)
        return true
    }

    override func mouseEntered(with event: NSEvent) {
        if event.trackingArea === seamlessArea { absoluteMove(event) }
    }

    override func mouseExited(with event: NSEvent) {
        if event.trackingArea === seamlessArea { input?.leaveGuestImage() }
    }

    override func mouseDown(with event: NSEvent) {
        guard let input else { return }
        input.interactionHandler?()
        window?.makeFirstResponder(self)
        if !captured && input.clickToCapture {
            input.setMouseCaptured(true)
            return
        }
        guard captured || absoluteMove(event) else { return }
        input.setMouseButtons(left: true, right: input.rightButton)
    }

    override func mouseUp(with event: NSEvent) {
        guard let input, captured || absoluteMove(event) else { return }
        input.setMouseButtons(left: false, right: input.rightButton)
    }

    override func rightMouseDown(with event: NSEvent) {
        input?.interactionHandler?()
        if input?.usesSeamlessMouse == true { window?.makeFirstResponder(self) }
        guard let input, captured || absoluteMove(event) else {
            super.rightMouseDown(with: event)
            return
        }
        input.setMouseButtons(left: input.leftButton, right: true)
    }

    override func rightMouseUp(with event: NSEvent) {
        guard let input, captured || absoluteMove(event) else { return }
        input.setMouseButtons(left: input.leftButton, right: false)
    }

    override func mouseMoved(with event: NSEvent) { move(event) }
    override func mouseDragged(with event: NSEvent) { move(event) }
    override func rightMouseDragged(with event: NSEvent) { move(event) }

    override func scrollWheel(with event: NSEvent) {
        guard let input else {
            super.scrollWheel(with: event)
            return
        }
        let modified = !event.modifierFlags.intersection([.control, .shift]).isEmpty
        let action = modified ? input.modifiedWheelAction : input.wheelAction
        if action == .seamlessWheel {
            guard input.usesSeamlessMouse, absoluteMove(event) else { return }
        }
        let delta = action.scrollingDelta(event.scrollingDeltaY,
                                          invertedFromDevice: event.isDirectionInvertedFromDevice)
        input.scrollWheel(delta: delta, precise: event.hasPreciseScrollingDeltas, modified: modified)
    }

    private func move(_ event: NSEvent) {
        if captured {
            input?.mouseMoved(dx: event.deltaX, dy: event.deltaY)
        } else {
            absoluteMove(event)
        }
    }

    private func applyCapture(_ capture: Bool) -> Bool {
        guard capture != captured else { return true }
        if capture {
            guard let window, window.isKeyWindow else { return false }
            window.acceptsMouseMovedEvents = true
            // Park the cursor in the middle of the screen view, then detach
            // it from the mouse so that it stays there while hidden.
            let centre = convert(NSPoint(x: bounds.midX, y: bounds.midY), to: nil)
            let screenPoint = window.convertPoint(toScreen: centre)
            if let screen = window.screen ?? NSScreen.main {
                let flipped = CGPoint(x: screenPoint.x, y: screen.frame.maxY - screenPoint.y)
                CGWarpMouseCursorPosition(flipped)
            }
            CGAssociateMouseAndMouseCursorPosition(0)
            NSCursor.hide()
            captured = true
        } else {
            CGAssociateMouseAndMouseCursorPosition(1)
            NSCursor.unhide()
            captured = false
        }
        return true
    }
}
#endif
