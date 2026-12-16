//
// PC98Key.swift: PC-98 keyboard codes.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// PC-98 key codes (the keyboard's make codes 0x00...0x7f), as the core's
/// keystat table names them. Any code 0x00...0x7f can be sent.
public enum PC98Key {
    public static let escape: UInt8 = 0x00
    public static let digit1: UInt8 = 0x01
    public static let digit0: UInt8 = 0x0a
    public static let minus: UInt8 = 0x0b
    public static let caret: UInt8 = 0x0c
    public static let yen: UInt8 = 0x0d
    public static let backspace: UInt8 = 0x0e
    public static let tab: UInt8 = 0x0f
    public static let at: UInt8 = 0x1a
    public static let leftBracket: UInt8 = 0x1b
    public static let enter: UInt8 = 0x1c
    public static let semicolon: UInt8 = 0x26
    public static let colon: UInt8 = 0x27
    public static let rightBracket: UInt8 = 0x28
    public static let comma: UInt8 = 0x30
    public static let period: UInt8 = 0x31
    public static let slash: UInt8 = 0x32
    public static let underscore: UInt8 = 0x33
    public static let space: UInt8 = 0x34
    public static let xfer: UInt8 = 0x35
    public static let rollUp: UInt8 = 0x36
    public static let rollDown: UInt8 = 0x37
    public static let insert: UInt8 = 0x38
    public static let delete: UInt8 = 0x39
    public static let up: UInt8 = 0x3a
    public static let left: UInt8 = 0x3b
    public static let right: UInt8 = 0x3c
    public static let down: UInt8 = 0x3d
    public static let homeClear: UInt8 = 0x3e
    public static let help: UInt8 = 0x3f
    public static let keypadMinus: UInt8 = 0x40
    public static let keypadSlash: UInt8 = 0x41
    public static let keypad7: UInt8 = 0x42
    public static let keypad8: UInt8 = 0x43
    public static let keypad9: UInt8 = 0x44
    public static let keypadAsterisk: UInt8 = 0x45
    public static let keypad4: UInt8 = 0x46
    public static let keypad5: UInt8 = 0x47
    public static let keypad6: UInt8 = 0x48
    public static let keypadPlus: UInt8 = 0x49
    public static let keypad1: UInt8 = 0x4a
    public static let keypad2: UInt8 = 0x4b
    public static let keypad3: UInt8 = 0x4c
    public static let keypadEquals: UInt8 = 0x4d
    public static let keypad0: UInt8 = 0x4e
    public static let keypadComma: UInt8 = 0x4f
    public static let keypadPeriod: UInt8 = 0x50
    public static let nfer: UInt8 = 0x51
    public static let vf1: UInt8 = 0x52
    public static let vf2: UInt8 = 0x53
    public static let vf3: UInt8 = 0x54
    public static let vf4: UInt8 = 0x55
    public static let vf5: UInt8 = 0x56
    public static let stop: UInt8 = 0x60
    public static let copy: UInt8 = 0x61
    public static let f1: UInt8 = 0x62
    public static let f10: UInt8 = 0x6b
    public static let shift: UInt8 = 0x70
    public static let capsLock: UInt8 = 0x71
    public static let kana: UInt8 = 0x72
    public static let graph: UInt8 = 0x73
    public static let control: UInt8 = 0x74
    /// The right SHIFT of the PC-9801-119 keyboard. The core takes it as
    /// SHIFT unless the guest selects that keyboard; it is also the only
    /// SHIFT that latches with XSHIFT (keystat.c), as NP2kai for Windows
    /// sends it for the right Shift key.
    public static let rightShift: UInt8 = 0x7d

    /// Function key F1...F10 (n = 1...10).
    public static func function(_ n: Int) -> UInt8 {
        precondition((1...10).contains(n))
        return f1 + UInt8(n - 1)
    }

    /// Function key vf1...vf5 (n = 1...5).
    public static func vf(_ n: Int) -> UInt8 {
        precondition((1...5).contains(n))
        return vf1 + UInt8(n - 1)
    }

    /// Lock keys: the PC-98 CAPS and カナ keys latch mechanically, so the
    /// frontend sends "down" when the lock turns on and "up" when it turns off.
    public static let lockKeys: Set<UInt8> = [capsLock, kana]
}
