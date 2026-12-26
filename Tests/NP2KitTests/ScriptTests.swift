//
// ScriptTests.swift: key and mouse scripts, the audio level meter.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

struct ScriptTests {
    @Test func parsesKeyScripts() throws {
        let script = try KeyScript("600:RETURN, 900:down,905:z+40,1000:0x3e,1001:kp5,1002:F10,1003:vf1,1004:GRPH+2")
        #expect(script.events == [
            .init(frame: 600, code: PC98Key.enter, hold: 6, name: "RETURN"),
            .init(frame: 900, code: PC98Key.down, hold: 6, name: "DOWN"),
            .init(frame: 905, code: 0x29, hold: 40, name: "Z"),
            .init(frame: 1000, code: PC98Key.homeClear, hold: 6, name: "0X3E"),
            .init(frame: 1001, code: PC98Key.keypad5, hold: 6, name: "KP5"),
            .init(frame: 1002, code: PC98Key.function(10), hold: 6, name: "F10"),
            .init(frame: 1003, code: PC98Key.vf1, hold: 6, name: "VF1"),
            .init(frame: 1004, code: PC98Key.graph, hold: 2, name: "GRPH"),
        ])
        #expect(script.lastFrame == 1009)
        #expect(try KeyScript("").isEmpty)
        #expect(try KeyScript("5:A,").events.count == 1)
    }

    @Test func namesCoverTheKeyboard() {
        let names = PC98KeyNames.table
        // Letters and digits as on the PC-98 keyboard.
        #expect(names["Q"] == 0x10 && names["P"] == 0x19)
        #expect(names["A"] == 0x1d && names["L"] == 0x25)
        #expect(names["Z"] == 0x29 && names["M"] == 0x2f)
        #expect(names["1"] == 0x01 && names["0"] == 0x0a)
        #expect(names["SPACE"] == PC98Key.space && names["ESC"] == PC98Key.escape)
        #expect(names["SHIFT"] == PC98Key.shift && names["CTRL"] == PC98Key.control)
        #expect(names["STOP"] == PC98Key.stop && names["COPY"] == PC98Key.copy)
        #expect(names["KP0"] == PC98Key.keypad0 && names["KPPLUS"] == PC98Key.keypadPlus)
        #expect(PC98KeyNames.code(for: "esc") == 0x00)
        #expect(PC98KeyNames.code(for: "0x7f") == 0x7f)
        #expect(PC98KeyNames.code(for: "0x80") == nil)
        // Every code is below 0x80 and no two keys share a name by accident.
        #expect(names.values.allSatisfy { $0 < 0x80 })
    }

    @Test func rejectsBadKeyScripts() {
        for bad in ["RETURN", "x:A", "600:NOSUCHKEY", "600:A+0", "600:A+x", "1:2:3", "-5:A"] {
            #expect(throws: ScriptError.self, "\(bad)") { try KeyScript(bad) }
        }
    }

    @Test func boundsDirectKeyEvents() {
        let script = KeyScript(events: [.init(frame: UInt64.max - 1, code: PC98Key.space)])
        #expect(script.lastFrame == UInt64.max)
        #expect(script.steps.last == .init(frame: .max, code: PC98Key.space, isDown: false))
    }

    @Test func stepsReleaseBeforePressing() throws {
        // A key typed twice in a row: release first at the shared frame.
        let script = try KeyScript("606:A,600:A")
        #expect(script.steps == [
            .init(frame: 600, code: 0x1d, isDown: true),
            .init(frame: 606, code: 0x1d, isDown: false),
            .init(frame: 606, code: 0x1d, isDown: true),
            .init(frame: 612, code: 0x1d, isDown: false),
        ])
        var cursor = KeyScript.Cursor(script)
        #expect(cursor.take(through: 599).isEmpty)
        #expect(cursor.take(through: 606).count == 3)
        #expect(!cursor.isFinished)
        #expect(cursor.take(through: 10_000).count == 1)
        #expect(cursor.isFinished)
    }

    @Test func keepsButtonsHeldAcrossMouseModes() throws {
        var cursor = try MouseScript.Cursor(MouseScript("0:@20/30,1:L+4,2:R+2,3:1/-2"))
        var left = false, right = false
        var moves = 0
        for frame: UInt64 in 0...5 {
            cursor.send(through: frame, move: { _, _ in
                #expect(left && right)
                moves += 1
            }, position: { point in
                if point == nil { left = false; right = false }
            }, buttons: { left = $0; right = $1 })
            #expect(left == (1..<5).contains(frame))
            #expect(right == (2..<4).contains(frame))
        }
        #expect(moves == 1)
        #expect(cursor.sent == 6)
    }

    @Test func parsesMouseScripts() throws {
        let script = try MouseScript("300:10/-5, 320:L, 340:r+10")
        #expect(script.steps == [
            .init(frame: 300, action: .move(dx: 10, dy: -5)),
            .init(frame: 320, action: .left(true)),
            .init(frame: 326, action: .left(false)),
            .init(frame: 340, action: .right(true)),
            .init(frame: 350, action: .right(false)),
        ])
        var position = 0
        #expect(script.steps(from: &position, through: 326).count == 3)
        let seamless = try MouseScript("11:L+2,10:@0/65535,13:@1/2,14:4/-5")
        #expect(seamless.steps == [
            .init(frame: 10, action: .position(x: 0, y: 65535)),
            .init(frame: 11, action: .left(true)),
            .init(frame: 13, action: .left(false)),
            .init(frame: 13, action: .position(x: 1, y: 2)),
            .init(frame: 14, action: .move(dx: 4, dy: -5)),
        ])
        #expect(throws: ScriptError.self) { try KeyScript("\(UInt64.max):z") }
        for bad in ["300:10", "300:X", "300:L+0", "a:L", "1:@1/-1", "2:@65536/0",
                    "3:@/1", "4:@1/2/", "\(UInt64.max):L+1"] {
            #expect(throws: ScriptError.self, "\(bad)") { try MouseScript(bad) }
        }
    }

    @MainActor
    @Test func scriptKeysGoThroughTheHostMapping() {
        // Every named key that a JIS keyboard has round-trips through a HID usage.
        let mapping = KeyMapping(layout: .jis)
        for name in ["A", "Z", "1", "0", "RETURN", "SPACE", "ESC", "SHIFT", "CTRL", "GRPH", "UP", "F1", "VF5", "KP7", "YEN", "NFER", "XFER"] {
            let code = PC98KeyNames.code(for: name)!
            let usage = mapping.hidUsage(forPC98Code: code)
            #expect(usage.flatMap { mapping.pc98Code(forHIDUsage: $0) } == code, "\(name)")
        }
        var events: [(UInt8, Bool)] = []
        let keyboard = KeyboardController(mapping: mapping) { events.append(($0, $1)) }
        keyboard.pressCode(PC98Key.stop)
        keyboard.releaseAll()
        #expect(events.map(\.0) == [PC98Key.stop, PC98Key.stop])
        #expect(events.map(\.1) == [true, false])
    }

    @MainActor
    @Test func sendsCtrlGrphDel() async throws {
        // The keys of NP2kai for Windows' Device > Keyboard > Send
        // Ctrl+Alt+Del: GRPH, CTRL and DEL down, then up (Windows releases
        // them in the order it pressed them, tap in the reverse order).
        let key = try #require(SendableKey.all.first { $0.name == "CTRL+GRPH+DEL" })
        var events: [(UInt8, Bool)] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { events.append(($0, $1)) }
        await keyboard.tap(key.code, modifiers: key.modifiers, holdFor: .zero)
        #expect(events.map(\.0) == [0x73, 0x74, 0x39, 0x39, 0x74, 0x73])
        #expect(events.map(\.1) == [true, true, true, false, false, false])
    }

    @MainActor
    @Test func taskManagerChordSharesHeldShift() async throws {
        let key = try #require(SendableKey.all.first { $0.name == "CTRL+SHIFT+ESC" })
        var events: [(UInt8, Bool)] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { events.append(($0, $1)) }
        await keyboard.tap(key.code, modifiers: key.modifiers, holdFor: .zero)
        #expect(events.map(\.0) == [0x74, 0x70, 0, 0, 0x70, 0x74])
        #expect(events.map(\.1) == [true, true, true, false, false, false])
        events.removeAll()
        keyboard.pressCode(PC98Key.shift)
        await keyboard.tap(key.code, modifiers: key.modifiers, holdFor: .zero)
        #expect(keyboard.heldCodes == [PC98Key.shift])
        #expect(events.map(\.0) == [0x70, 0x74, 0, 0, 0x74])
        keyboard.releaseCode(PC98Key.shift)
        #expect(events.last?.0 == 0x70 && events.last?.1 == false)
    }

    @MainActor
    @Test func interruptedChordLeavesNewPressAlone() async {
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { _, _ in }
        let pending = Task { @MainActor in
            await keyboard.tap(PC98Key.escape, modifiers: [PC98Key.shift], holdFor: .seconds(30))
        }
        let deadline = ContinuousClock.now + .seconds(2)
        while !keyboard.heldCodes.contains(PC98Key.escape) && ContinuousClock.now < deadline {
            await Task.yield()
        }
        #expect(keyboard.heldCodes == [PC98Key.shift, PC98Key.escape])
        keyboard.releaseAll()
        keyboard.pressCode(PC98Key.shift)
        pending.cancel()
        await pending.value
        #expect(keyboard.heldCodes == [PC98Key.shift])
        keyboard.releaseAll()
    }

    @MainActor
    @Test func sendsUnderscoreWithShift() async throws {
        // The ろ key types “_” only with SHIFT (the BIOS's key table), so
        // Send Key > _ presses SHIFT with it, as paste does.
        let key = try #require(SendableKey.all.first { $0.name == "_" })
        var events: [(UInt8, Bool)] = []
        let keyboard = KeyboardController(mapping: KeyMapping(layout: .jis)) { events.append(($0, $1)) }
        await keyboard.tap(key.code, modifiers: key.modifiers, holdFor: .zero)
        #expect(events.map(\.0) == [PC98Key.shift, PC98Key.underscore, PC98Key.underscore, PC98Key.shift])
        #expect(events.map(\.1) == [true, true, false, false])
        #expect(TextKeystrokes.strokes(for: "_").map(\.code) == [key.code])
    }

    @Test func measuresAudioLevels() {
        var meter = AudioLevelMeter()
        meter.add([Int16](repeating: 0, count: 100), window: 0)
        meter.add([16384, -16384, 16384, -16384], window: 1)
        meter.add([Int16.min], window: 1)
        let windows = meter.allWindows
        #expect(windows.count == 2)
        #expect(windows[0].level == .init(peak: 0, rms: 0, samples: 100))
        #expect(windows[1].level.peak == 1)
        #expect(abs(windows[1].level.rms - (4 * 0.25 + 1).squareRoot() / 5.squareRoot()) < 1e-9)
        #expect(meter.overall.samples == 105)
        #expect(AudioLevelMeter.Level.decibels(0.5) < -6 && AudioLevelMeter.Level.decibels(0.5) > -6.1)
        #expect(AudioLevelMeter.Level.decibels(0) == -.infinity)
        #expect(AudioOutput.Statistics.rms(sumSquares: 4 * 16384 * 16384, samples: 4) == 0.5)
    }

    @Test func hardDiskAttachOrder() {
        // Defaults (IDE2TYPE is the CD-ROM drive).
        #expect(DiskSlot.attachOrder(ideTypes: ["1", "2", "1", "1"], kind: .pc9821) ==
                [.ide(0), .ide(2), .ide(3), .scsi(0), .scsi(1), .scsi(2), .scsi(3)])
        #expect(DiskSlot.attachOrder(ideTypes: ["2", "1", "0", "1"], kind: .pc9821) ==
                [.ide(1), .ide(3), .scsi(0), .scsi(1), .scsi(2), .scsi(3)])
        #expect(DiskSlot.attachOrder(ideTypes: [], kind: .pc9821).prefix(3) == [.ide(0), .ide(2), .ide(3)])
        // The PC-9801 machine has no IDE types: the two SASI units, then SCSI.
        let pc9801: [DiskSlot] = [.ide(0), .ide(1), .scsi(0), .scsi(1), .scsi(2), .scsi(3)]
        #expect(DiskSlot.attachOrder(ideTypes: ["2", "2", "2", "2"], kind: .pc9801) == pc9801)
        #expect(CoreCatalog(.pc9801).attachOrder(ideTypes: []) == pc9801)
        #expect(CoreCatalog(.pc9801).hardDiskSlots == pc9801)
        #expect(CoreCatalog(.pc9821).hardDiskSlots.count == 8)
    }

    @Test func toneDivisors() {
        #expect(TestDisks.toneDivisor(hz: 1000) == 2457)
        #expect(TestDisks.toneDivisor(hz: 1_000_000) == 0x80)
        #expect(TestDisks.text(fromTextVRAM: [0x41, 0xe1, 0x00, 0xe1, 0x42, 0xe1, 0x20, 0xe1]) == "A B")
    }
}
