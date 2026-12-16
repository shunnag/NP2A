//
// KeyMappingTests.swift: host keys to PC-98 key codes.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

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
            #expect(mapping.pc98Code(forHIDUsage: HIDUsage.rightShift) == PC98Key.shift)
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
        controller.keyDown(hidUsage: HIDUsage.rightShift) // same PC-98 key
        controller.keyUp(hidUsage: HIDUsage.leftShift)    // still held by the right one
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

    @Test func gamepadMapping() {
        let buttons = GamepadInput.buttons(up: true, down: true, left: true, right: false,
                                           a: true, b: false, x: false, y: true)
        #expect(buttons == [.left, .button1, .rapid2])
        #expect(GamepadInput.keys(for: [.up, .button2]) == [PC98Key.up, PC98Key.enter])
    }
}
