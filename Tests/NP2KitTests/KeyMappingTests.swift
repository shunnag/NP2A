//
// KeyMappingTests.swift: host keys to PC-98 key codes.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if os(macOS)
import AppKit
#endif
import GameController
import Testing
@testable import NP2Kit

struct KeyMappingTests {
    let jis = KeyMapping(layout: .jis)
    let ansi = KeyMapping(layout: .ansi)
    let iso = KeyMapping(layout: .iso)

    @Test func lettersAndDigitsFollowThePC98Matrix() {
        for mapping in [jis, ansi, iso] {
            #expect(mapping.pc98Code(forHIDUsage: 0x14) == 0x10) // Q
            #expect(mapping.pc98Code(forHIDUsage: 0x04) == 0x1d) // A
            #expect(mapping.pc98Code(forHIDUsage: 0x1d) == 0x29) // Z
            #expect(mapping.pc98Code(forHIDUsage: 0x10) == 0x2f) // M
            #expect(mapping.pc98Code(forHIDUsage: 0x1e) == 0x01) // 1
            #expect(mapping.pc98Code(forHIDUsage: 0x27) == 0x0a) // 0
            #expect(mapping.pc98Code(forHIDUsage: 0x2c) == 0x34) // space
            #expect(mapping.pc98Code(forHIDUsage: 0x28) == 0x1c) // return
        }
        // Every PC-98 code of the main block is reachable on JIS.
        let codes = Set((0...0xff).compactMap { jis.pc98Code(forHIDUsage: UInt16($0)) })
        for code in UInt8(0x00)...UInt8(0x34) {
            #expect(codes.contains(code), "JIS lacks \(code)")
        }
    }

    @Test func jisPunctuationMatchesLegends() {
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.equals) == PC98Key.caret)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.international3) == PC98Key.yen)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.leftBracket) == PC98Key.at)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.rightBracket) == PC98Key.leftBracket)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.apostrophe) == PC98Key.colon)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.backslash) == PC98Key.rightBracket)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.international1) == PC98Key.underscore)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.lang2) == PC98Key.nfer)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.lang1) == PC98Key.xfer)
        #expect(jis.pc98Code(forHIDUsage: HIDUsage.grave) == nil)
    }

    @Test func ansiFollowsUpstreamConventions() {
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.grave) == PC98Key.yen)
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.equals) == PC98Key.caret)
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.leftBracket) == PC98Key.at)
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.backslash) == PC98Key.rightBracket)
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.apostrophe) == PC98Key.colon)
        #expect(iso.pc98Code(forHIDUsage: HIDUsage.nonUSBackslash) == PC98Key.underscore)
        // NFER/XFER on Command only when asked.
        #expect(ansi.pc98Code(forHIDUsage: HIDUsage.leftGUI) == nil)
        let command = KeyMapping(layout: .ansi, conversionKeys: .commandKeys)
        #expect(command.pc98Code(forHIDUsage: HIDUsage.leftGUI) == PC98Key.nfer)
        #expect(command.pc98Code(forHIDUsage: HIDUsage.rightGUI) == PC98Key.xfer)
    }

    @Test func modifiersAndSpecialKeys() {
        for mapping in [jis, ansi] {
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.leftShift) == PC98Key.shift)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.rightShift) == PC98Key.rightShift)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.leftControl) == PC98Key.control)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.leftAlt) == PC98Key.graph)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.rightAlt) == PC98Key.graph)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.f1) == PC98Key.f1)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.f10) == PC98Key.f10)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.f11) == PC98Key.vf1)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.f15) == PC98Key.vf5)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.pause) == PC98Key.stop)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.printScreen) == PC98Key.copy)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.end) == PC98Key.help)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.home) == PC98Key.homeClear)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.insert) == PC98Key.insert)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.deleteForward) == PC98Key.delete)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.pageUp) == PC98Key.rollUp)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.pageDown) == PC98Key.rollDown)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.keypad0) == PC98Key.keypad0)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.keypad1) == PC98Key.keypad1)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.keypad1 + 8) == PC98Key.keypad9)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.keypadEquals) == PC98Key.keypadEquals)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.keypadComma) == PC98Key.keypadComma)
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.numLockClear) == PC98Key.homeClear)
            // Caps Lock is a lock key, not a table entry.
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.capsLock) == nil)
        }
    }

    @Test func macVirtualKeyCodes() {
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x00) == 0x04) // A
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x24) == HIDUsage.enter)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x5d) == HIDUsage.international3) // ¥
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x5e) == HIDUsage.international1) // _
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x66) == HIDUsage.lang2) // 英数
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x68) == HIDUsage.lang1) // かな
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x3a) == HIDUsage.leftAlt)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x69) == HIDUsage.f13)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x72) == HIDUsage.insert)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x3f) == nil) // fn
        // ISO: § and ` swap back to their physical places.
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x0a, layout: .ansi) == HIDUsage.nonUSBackslash)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x0a, layout: .iso) == HIDUsage.grave)
        #expect(MacVirtualKeyCodes.hidUsage(forKeyCode: 0x32, layout: .iso) == HIDUsage.nonUSBackslash)
        // Through the JIS table: kVK_JIS_Yen is ¥.
        let usage = MacVirtualKeyCodes.hidUsage(forKeyCode: 0x5d, layout: .jis)!
        #expect(KeyMapping(layout: .jis).pc98Code(forHIDUsage: usage) == PC98Key.yen)
        // The table is a bijection on the keys it knows.
        let values = Array(MacVirtualKeyCodes.table.values)
        #expect(Set(values).count == values.count)
    }

    @MainActor
    @Test func controllerTracksKeysAndLocks() {
        var events: [(UInt8, Bool)] = []
        let controller = KeyboardController(mapping: KeyMapping(layout: .ansi)) { events.append(($0, $1)) }
        controller.keyDown(hidUsage: 0x04) // A
        controller.keyDown(hidUsage: 0x04) // auto-repeat: ignored
        controller.keyDown(hidUsage: HIDUsage.leftShift)
        controller.keyDown(hidUsage: HIDUsage.leftShift)  // auto-repeat: ignored
        #expect(events.map(\.0) == [0x1d, PC98Key.shift])
        #expect(controller.heldCodes == [0x1d, PC98Key.shift])
        #expect(controller.keyDown(hidUsage: 0xff) == false)

        controller.setCapsLock(true)
        controller.toggleKanaLock()
        events.removeAll()
        controller.releaseAll()
        #expect(Set(events.map(\.0)) == [0x1d, PC98Key.shift])
        #expect(events.allSatisfy { !$0.1 })
        // Locks stay on.
        #expect(controller.capsLock && controller.kanaLock)
        events.removeAll()
        controller.setCapsLock(false)
        #expect(events.count == 1 && events[0] == (PC98Key.capsLock, false))
    }

    @MainActor
    @Test func focusLossEndsOnlyMomentaryF12() {
        let input = InputController(mapping: KeyMapping(layout: .ansi, f12: .noWait))
        var changes: [NoWaitChange] = []
        input.noWaitHandler = { changes.append($0) }
        _ = input.f12(pressed: true)
        input.focusLost()
        input.focusLost()
        #expect(changes == [.on, .off])
        _ = input.f12(pressed: false) // late key-up
        #expect(changes == [.on, .off])

        input.keyboard.mapping.f12 = .noWaitToggle
        _ = input.f12(pressed: true)
        input.focusLost()
        _ = input.f12(pressed: false)
        #expect(changes == [.on, .off, .toggle])
    }

    #if os(macOS)
    @MainActor
    @Test func f12ReleasesTheOriginalBinding() throws {
        var codes: [UInt8] = []
        var changes: [NoWaitChange] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .ansi)) { code, down in
            codes.append(down ? code : code | 0x80)
        }
        let input = InputController(keyboard: keyboard)
        input.noWaitHandler = { changes.append($0) }
        let view = EmulatorMTKView(frame: .zero, device: nil)
        view.input = input
        func key(_ type: NSEvent.EventType, repeatKey: Bool = false) throws -> NSEvent {
            try #require(NSEvent.keyEvent(with: type, location: .zero, modifierFlags: [], timestamp: 0,
                                         windowNumber: 0, context: nil, characters: "", charactersIgnoringModifiers: "",
                                         isARepeat: repeatKey, keyCode: 0x6f))
        }
        view.keyDown(with: try key(.keyDown))
        keyboard.mapping.f12 = .noWait
        view.keyUp(with: try key(.keyUp))
        #expect(codes == [PC98Key.vf2, PC98Key.vf2 | 0x80])
        #expect(keyboard.heldCodes.isEmpty)
        #expect(changes.isEmpty)

        view.keyDown(with: try key(.keyDown))
        keyboard.mapping.f12 = .copy
        view.keyDown(with: try key(.keyDown, repeatKey: true))
        view.keyUp(with: try key(.keyUp))
        #expect(codes.count == 2)
        #expect(changes == [.on, .off])
    }

    @Test func seamlessMouseFollowsTheMetalViewport() throws {
        let bounds = CGRect(x: 20, y: 10, width: 800, height: 600)
        let size = CGSize(width: 1600, height: 1200)
        let viewport = ScreenGeometry.pixelFit(CGSize(width: 640, height: 400), in: size)
        func position(_ x: CGFloat, _ y: CGFloat, flipped: Bool = false) -> (x: UInt16, y: UInt16)? {
            ScreenGeometry.mousePosition(CGPoint(x: x, y: y), bounds: bounds, flipped: flipped,
                                         drawable: size, viewport: viewport)
        }
        #expect(position(20, 561) == nil)
        #expect(position(20, 60) == nil)
        #expect(position(820, 250) == nil)
        #expect(position(20, 560)?.y == 0)
        #expect(position(20, 60, flipped: true)?.y == 0)
        let centre = try #require(position(420, 310))
        #expect(centre.x == 32768 && centre.y == 32768)
        let last = try #require(position(819.999, 60.001))
        #expect(last.x == 65535 && last.y == 65535)
        #expect(position(.nan, 200) == nil)
        #expect(ScreenGeometry.mousePosition(.zero, bounds: bounds, flipped: true,
                                             drawable: size, viewport: .zero) == nil)
    }

    @MainActor
    @Test func seamlessMouseReleasesBothButtonsOnExitCaptureAndFocusLoss() {
        let input = InputController()
        input.captureHandler = { _ in true }
        input.pointAtGuest((1, 5))
        #expect(!input.pointingAtGuest)
        input.seamlessMouse = true
        var restored = 0
        input.restorePointer = { restored += 1 }
        func drag() {
            input.pointAtGuest((65535, 0))
            input.setMouseButtons(left: true, right: true)
            #expect(input.pointingAtGuest && input.leftButton && input.rightButton)
        }
        func released() {
            #expect(!input.pointingAtGuest && !input.leftButton && !input.rightButton)
        }
        drag()
        input.leaveGuestImage()
        released()
        drag()
        input.focusLost()
        released()
        drag()
        input.clickToCapture = true
        released()
        #expect(!input.usesSeamlessMouse)
        input.clickToCapture = false
        drag()
        input.setMouseCaptured(true)
        released()
        #expect(input.isMouseCaptured && !input.usesSeamlessMouse)
        input.setMouseCaptured(false)
        drag()
        input.seamlessMouse = false
        released()
        #expect(restored == 5)
    }

    /// Use the real screen event path, replacing only the platform call
    /// that would hide and lock the Mac's pointer.
    @MainActor
    @Test func screenClickRespectsCapturePreference() throws {
        let input = InputController()
        let playback = EmulatorSession()
        input.interactionHandler = { playback.resumeOnInput() }
        playback.speedMode = .untilInput
        let view = EmulatorMTKView(frame: .zero, device: nil)
        view.input = input
        var captures: [Bool] = []
        input.captureHandler = { captures.append($0); return true }
        let click = try #require(NSEvent.mouseEvent(with: .leftMouseDown, location: .zero, modifierFlags: [],
                                                  timestamp: 0, windowNumber: 0, context: nil,
                                                  eventNumber: 1, clickCount: 1, pressure: 1))
        input.clickToCapture = false
        view.mouseMoved(with: click)
        #expect(playback.speedMode == .untilInput)
        view.mouseDown(with: click)
        #expect(playback.speedMode == .normal)
        #expect(captures.isEmpty && !input.isMouseCaptured && !input.leftButton)
        input.toggleMouseCapture()
        #expect(input.isMouseCaptured)
        input.toggleMouseCapture()
        #expect(captures == [true, false])

        input.clickToCapture = true
        playback.speedMode = .untilInput
        view.mouseDown(with: click)
        #expect(playback.speedMode == .normal)
        #expect(input.isMouseCaptured && !input.leftButton)
        input.focusLost()
        #expect(!input.isMouseCaptured && captures == [true, false, true, false])
        input.clickToCapture = false
        view.mouseDown(with: click)
        #expect(!input.isMouseCaptured && captures.count == 4)
    }

    /// A Command shortcut never reaches the guest: SHIFT, then ⇧⌘M (Capture
    /// Mouse), sends SHIFT's press and release only. The GUI pass's single
    /// "a" came from its input driver, which posts virtual key 0 (A) for a
    /// key name it does not know, such as "shift".
    @MainActor
    @Test func commandShortcutsDoNotReachTheGuest() throws {
        var events: [(UInt8, Bool)] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .ansi)) { events.append(($0, $1)) }
        let input = InputController(keyboard: keyboard)
        let view = EmulatorMTKView(frame: .zero, device: nil)
        view.input = input
        // Through CGEvent, which keeps the device-dependent bits that tell
        // the left and right keys apart.
        func flags(_ keyCode: UInt16, _ flags: NSEvent.ModifierFlags, device: UInt64) throws -> NSEvent {
            let event = try #require(CGEvent(keyboardEventSource: nil, virtualKey: keyCode, keyDown: true))
            event.type = .flagsChanged
            event.flags = CGEventFlags(rawValue: UInt64(flags.rawValue) | device)
            return try #require(NSEvent(cgEvent: event))
        }
        func key(_ type: NSEvent.EventType, _ keyCode: UInt16, _ characters: String,
                 _ flags: NSEvent.ModifierFlags) throws -> NSEvent {
            try #require(NSEvent.keyEvent(with: type, location: .zero, modifierFlags: flags, timestamp: 0,
                                          windowNumber: 0, context: nil, characters: characters,
                                          charactersIgnoringModifiers: characters.lowercased(), isARepeat: false,
                                          keyCode: keyCode))
        }
        // Left Shift (device bit 0x2) alone: the guest's SHIFT.
        view.flagsChanged(with: try flags(0x38, .shift, device: 0x2))
        view.flagsChanged(with: try flags(0x38, [], device: 0))
        // ⇧⌘M. The menu takes the key down; were it to come here, it is
        // still no PC-98 input, and neither is its key up.
        view.flagsChanged(with: try flags(0x38, .shift, device: 0x2))
        view.flagsChanged(with: try flags(0x37, [.shift, .command], device: 0x2 | 0x8))
        view.keyDown(with: try key(.keyDown, 46, "M", [.shift, .command]))
        view.keyUp(with: try key(.keyUp, 46, "M", [.shift, .command]))
        view.flagsChanged(with: try flags(0x37, .shift, device: 0x2))
        view.flagsChanged(with: try flags(0x38, [], device: 0))
        #expect(events.map(\.0) == [PC98Key.shift, PC98Key.shift, PC98Key.shift, PC98Key.shift])
        #expect(events.map(\.1) == [true, false, true, false])
        #expect(keyboard.heldCodes.isEmpty)
        // A modifier event with a key code that is no modifier's (0 is A)
        // is ignored, as is a key up whose key down never came.
        events.removeAll()
        view.flagsChanged(with: try flags(0x00, .shift, device: 0x2))
        view.keyUp(with: try key(.keyUp, 0, "a", []))
        #expect(events.isEmpty)
        withExtendedLifetime(input) {}
    }
    #endif

    @Test func pastedTextBecomesStrokes() {
        let strokes = TextKeystrokes.strokes(for: "Ab1!\r\n\"*é")
        #expect(strokes == [
            .init(code: 0x1d, shift: true),
            .init(code: 0x2d, shift: false),
            .init(code: 0x01, shift: false),
            .init(code: 0x01, shift: true),
            .init(code: PC98Key.enter, shift: false),
            .init(code: 0x02, shift: true),
            .init(code: PC98Key.colon, shift: true),
        ])
    }

    @Test func virtualJoystickAxes() {
        let axis = GamepadInput.axis
        #expect(axis(0, false, false) == 32768)
        #expect(axis(-0.5, false, false) == 16384)
        #expect(axis(0.5, false, false) == 49151)
        #expect(axis(-2, false, false) == 0)
        #expect(axis(1, false, false) == 65535)
        #expect(axis(0.2, true, false) == 0)
        #expect(axis(-0.8, false, true) == 65535)
        #expect(axis(.nan, false, false) == 32768)
    }

    @MainActor
    @Test func gamepadAndKeyboardReleaseTheirOwnKeys() {
        var edges: [UInt8] = []
        let keyboard = KeyboardController(mapping: ansi) { code, down in
            edges.append(down ? code : code | 0x80)
        }
        let cases: [(UInt16, JoystickButtons, UInt8)] = [
            (HIDUsage.up, .up, PC98Key.up), (HIDUsage.down, .down, PC98Key.down),
            (HIDUsage.left, .left, PC98Key.left), (HIDUsage.right, .right, PC98Key.right),
            (HIDUsage.space, .button1, PC98Key.space), (HIDUsage.enter, .button2, PC98Key.enter),
            (HIDUsage.escape, .rapid1, PC98Key.escape), (HIDUsage.leftShift, .rapid2, PC98Key.shift)
        ]
        for (usage, buttons, code) in cases {
            let keys = GamepadInput.keys(for: buttons)
            for padFirst in [false, true] {
                for padUpFirst in [false, true] {
                    edges.removeAll()
                    if padFirst { keyboard.setGamepadKeys(keys) }
                    keyboard.keyDown(hidUsage: usage)
                    if !padFirst { keyboard.setGamepadKeys(keys) }
                    keyboard.setGamepadKeys(keys)
                    if padUpFirst { keyboard.setGamepadKeys([]) } else { keyboard.keyUp(hidUsage: usage) }
                    #expect(edges == [code])
                    if padUpFirst { keyboard.keyUp(hidUsage: usage) } else { keyboard.setGamepadKeys([]) }
                    #expect(edges == [code, code | 0x80])
                    #expect(keyboard.heldCodes.isEmpty)
                }
            }
        }
    }

    @MainActor
    @Test func gamepadHandoffDropsOldCallbacks() throws {
        let keyboard = KeyboardController(mapping: ansi) { _, _ in }
        let input = GamepadInput(mode: .keys, keyboard: keyboard)
        let first = GCController.withExtendedGamepad()
        let second = GCController.withExtendedGamepad()
        let a = try #require(first.extendedGamepad)
        let b = try #require(second.extendedGamepad)
        a.buttonA.setValue(1)
        b.buttonB.setValue(1)
        input.attach(a)
        #expect(keyboard.heldCodes == [PC98Key.space])
        let stale = try #require(a.valueChangedHandler)
        input.attach(b)
        #expect(a.valueChangedHandler == nil)
        stale(a, a.buttonA)
        #expect(keyboard.heldCodes == [PC98Key.enter])
        input.mode = .off
        #expect(keyboard.heldCodes.isEmpty)
        input.mode = .keys
        #expect(keyboard.heldCodes == [PC98Key.enter])

        keyboard.releaseAll()
        keyboard.keyDown(hidUsage: HIDUsage.enter)
        input.stop()
        #expect(b.valueChangedHandler == nil)
        #expect(keyboard.heldCodes == [PC98Key.enter])
        keyboard.keyUp(hidUsage: HIDUsage.enter)
        #expect(keyboard.heldCodes.isEmpty)
    }

    @Test func gamepadMapping() {
        let buttons = GamepadInput.buttons(up: true, down: true, left: true, right: false,
                                           a: true, b: false, x: false, y: true)
        #expect(buttons == [.left, .button1, .rapid2])
        #expect(GamepadInput.keys(for: [.up, .button2]) == [PC98Key.up, PC98Key.enter])
    }

    /// The button mapping sheet's model: Windows' Joy1_btn bytes (bit 0
    /// trigger 1, bit 1 trigger 2, bit 2 rapid fire, as joymng.cpp reads
    /// them) in their stored form, and the joystick buttons they make.
    @MainActor
    @Test func gamepadButtonMapping() {
        let standard = GamepadButtonMapping.standard
        #expect(standard.rawValue == "01 02 05 06")
        #expect(GamepadButtonMapping(rawValue: "01 02 05 06") == standard)
        // Windows' own default, 1 2 2 1, without rapid fire.
        let windows = GamepadButtonMapping(rawValue: "01 02 02 01")
        #expect(windows != nil)
        #expect(windows?[.x] == [.trigger2] && windows?[.y] == [.trigger1])
        #expect(windows?.joystickButtons(pressed: [.x, .y]) == [.button1, .button2])
        // Malformed: not four bytes, or a byte with bits beyond rapid fire.
        for bad in ["", "01 02 05", "01 02 05 06 07", "01 02 05 08", "zz 02 05 06", "01,02,05,06"] {
            #expect(GamepadButtonMapping(rawValue: bad) == nil, "\(bad)")
        }
        // Both triggers on one button; rapid fire turns both into rapid ones.
        var mapping = standard
        mapping[.a] = [.trigger1, .trigger2]
        mapping[.b] = [.trigger1, .trigger2, .rapidFire]
        mapping[.x] = []
        mapping[.y] = [.rapidFire]
        #expect(mapping.rawValue == "03 07 00 04")
        #expect(mapping.joystickButtons(pressed: [.a]) == [.button1, .button2])
        #expect(mapping.joystickButtons(pressed: [.b]) == [.rapid1, .rapid2])
        #expect(mapping.joystickButtons(pressed: [.x, .y]).isEmpty)
        #expect(GamepadInput.buttons(up: false, down: true, left: false, right: false,
                                     a: true, b: false, x: true, y: false, mapping: mapping) == [.down, .button1, .button2])
        // Only the three bits are kept.
        mapping[.x] = GamepadButtonMapping.Action(rawValue: 0xff)
        #expect(mapping[.x] == [.trigger1, .trigger2, .rapidFire])
        // Stored and read back through the preferences, and restored.
        let store = MemoryPreferenceStore()
        let preferences = AppPreferences(store: store)
        #expect(preferences.gamepadButtons == standard && preferences.gamepadDPad)
        preferences.gamepadButtons = mapping
        preferences.gamepadDPad = false
        #expect(store.values["NP2A.gamepadButtons"] as? String == "03 07 07 04")
        let reread = AppPreferences(store: store)
        #expect(reread.gamepadButtons == mapping && !reread.gamepadDPad)
        store.set("garbage", forKey: "NP2A.gamepadButtons")
        #expect(AppPreferences(store: store).gamepadButtons == standard)
        reread.restoreDefaults([.gamepadButtons, .gamepadDPad])
        #expect(reread.gamepadButtons == standard && reread.gamepadDPad)
        #expect(reread.isAtDefaults([.gamepadButtons, .gamepadDPad]))
    }
}
