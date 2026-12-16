//
// KeyMapping.swift: host keys (USB HID usages) to PC-98 key codes.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// What the F12 key does: NP2kai for Windows' Device > Keyboard > F12 menu
/// (F12_COPY; the key codes of f12keys in windows/winkbd.cpp), and NP2A's
/// own vf2.
public enum F12Key: String, CaseIterable, Sendable, Identifiable {
    /// vf2, as F11...F15 are vf1...vf5 (NP2A's default).
    case vf2
    /// Captures or releases the mouse.
    case mouseCapture
    case copy, stop, keypadEquals, keypadComma
    /// The two keys NP2kai calls user keys (codes 76h and 77h).
    case userKey1, userKey2
    /// Runs the machine without waiting (Machine > Speed > No Wait) while F12
    /// is held, or switches that on and off.
    case noWait, noWaitToggle

    public var id: String { rawValue }

    /// The PC-98 key F12 presses, or nil for the choices that are actions.
    public var pc98Code: UInt8? {
        switch self {
        case .vf2: PC98Key.vf2
        case .copy: PC98Key.copy
        case .stop: PC98Key.stop
        case .keypadEquals: PC98Key.keypadEquals
        case .keypadComma: PC98Key.keypadComma
        case .userKey1: 0x76
        case .userKey2: 0x77
        case .mouseCapture, .noWait, .noWaitToggle: nil
        }
    }

    /// Whether NP2A does what the choice says (all of them now).
    public var isAvailable: Bool { true }

    /// What pressing (or releasing) F12 does to No Wait, for the two No
    /// Wait choices: on while held, or switched at each press.
    public func noWaitChange(pressed: Bool) -> NoWaitChange? {
        switch self {
        case .noWait: pressed ? .on : .off
        case .noWaitToggle: pressed ? .toggle : nil
        default: nil
        }
    }
}

/// A change of Machine > Speed that F12 asks for (F12Key.noWait...).
public enum NoWaitChange: Sendable, Equatable {
    case on, off, toggle
}

/// Physical layout of the host keyboard.
public enum KeyboardLayoutType: String, CaseIterable, Sendable, Codable {
    /// Japanese (JIS): has ¥, _, 英数 and かな keys.
    case jis
    /// US (ANSI).
    case ansi
    /// International (ISO): an extra key left of Z.
    case iso
}

/// Host keys that act as NFER (無変換) and XFER (変換), which ANSI and ISO
/// keyboards lack. JIS keyboards always use 英数 and かな.
public enum ConversionKeyMapping: String, CaseIterable, Sendable, Codable {
    /// No extra keys (use the Send Key menu).
    case none
    /// Left Command = NFER, right Command = XFER.
    case commandKeys
}

/// USB HID keyboard usages (page 7) that the tables use.
public enum HIDUsage {
    public static let a: UInt16 = 0x04
    public static let z: UInt16 = 0x1d
    public static let digit1: UInt16 = 0x1e
    public static let digit0: UInt16 = 0x27
    public static let enter: UInt16 = 0x28
    public static let escape: UInt16 = 0x29
    public static let backspace: UInt16 = 0x2a
    public static let tab: UInt16 = 0x2b
    public static let space: UInt16 = 0x2c
    public static let minus: UInt16 = 0x2d
    public static let equals: UInt16 = 0x2e
    public static let leftBracket: UInt16 = 0x2f
    public static let rightBracket: UInt16 = 0x30
    public static let backslash: UInt16 = 0x31
    public static let nonUSHash: UInt16 = 0x32
    public static let semicolon: UInt16 = 0x33
    public static let apostrophe: UInt16 = 0x34
    public static let grave: UInt16 = 0x35
    public static let comma: UInt16 = 0x36
    public static let period: UInt16 = 0x37
    public static let slash: UInt16 = 0x38
    public static let capsLock: UInt16 = 0x39
    public static let f1: UInt16 = 0x3a
    public static let f10: UInt16 = 0x43
    public static let f11: UInt16 = 0x44
    public static let f12: UInt16 = 0x45
    public static let printScreen: UInt16 = 0x46
    public static let scrollLock: UInt16 = 0x47
    public static let pause: UInt16 = 0x48
    public static let insert: UInt16 = 0x49
    public static let home: UInt16 = 0x4a
    public static let pageUp: UInt16 = 0x4b
    public static let deleteForward: UInt16 = 0x4c
    public static let end: UInt16 = 0x4d
    public static let pageDown: UInt16 = 0x4e
    public static let right: UInt16 = 0x4f
    public static let left: UInt16 = 0x50
    public static let down: UInt16 = 0x51
    public static let up: UInt16 = 0x52
    public static let numLockClear: UInt16 = 0x53
    public static let keypadSlash: UInt16 = 0x54
    public static let keypadAsterisk: UInt16 = 0x55
    public static let keypadMinus: UInt16 = 0x56
    public static let keypadPlus: UInt16 = 0x57
    public static let keypadEnter: UInt16 = 0x58
    public static let keypad1: UInt16 = 0x59
    public static let keypad0: UInt16 = 0x62
    public static let keypadPeriod: UInt16 = 0x63
    public static let nonUSBackslash: UInt16 = 0x64
    public static let keypadEquals: UInt16 = 0x67
    public static let f13: UInt16 = 0x68
    public static let f14: UInt16 = 0x69
    public static let f15: UInt16 = 0x6a
    public static let keypadComma: UInt16 = 0x85
    public static let international1: UInt16 = 0x87  // JIS _ (ろ)
    public static let international2: UInt16 = 0x88  // カタカナ/ひらがな
    public static let international3: UInt16 = 0x89  // JIS ¥
    public static let international4: UInt16 = 0x8a  // 変換
    public static let international5: UInt16 = 0x8b  // 無変換
    public static let lang1: UInt16 = 0x90  // かな
    public static let lang2: UInt16 = 0x91  // 英数
    public static let leftControl: UInt16 = 0xe0
    public static let leftShift: UInt16 = 0xe1
    public static let leftAlt: UInt16 = 0xe2
    public static let leftGUI: UInt16 = 0xe3
    public static let rightControl: UInt16 = 0xe4
    public static let rightShift: UInt16 = 0xe5
    public static let rightAlt: UInt16 = 0xe6
    public static let rightGUI: UInt16 = 0xe7
}

/// Maps HID usages to PC-98 key codes.
///
/// Keys map by position. Letters, digits, function keys, the editing block
/// and the keypad are the same for every layout. The punctuation keys follow
/// the PC-98 layout where the host keyboard has the same legend (JIS), and
/// otherwise the conventions of the upstream SDL frontend: on ANSI, ` is
/// ¥, = is ^, [ is @, ] is [, ' is : and \ is ]. Option is GRPH, Control is
/// CTRL. Caps Lock and カナ are lock keys handled by KeyboardController.
public struct KeyMapping: Sendable, Equatable {
    public var layout: KeyboardLayoutType
    public var conversionKeys: ConversionKeyMapping
    /// What F12 does.
    public var f12: F12Key
    /// Page Up is ROLL DOWN and Page Down ROLL UP.
    public var swapsPageKeys: Bool

    public init(layout: KeyboardLayoutType, conversionKeys: ConversionKeyMapping = .none,
                f12: F12Key = .vf2, swapsPageKeys: Bool = false) {
        self.layout = layout
        self.conversionKeys = conversionKeys
        self.f12 = f12
        self.swapsPageKeys = swapsPageKeys
    }

    /// PC-98 key code for a HID usage, or nil when the key has no
    /// counterpart.
    public func pc98Code(forHIDUsage usage: UInt16) -> UInt8? {
        if usage == HIDUsage.f12 {
            return f12.pc98Code
        }
        if swapsPageKeys {
            if usage == HIDUsage.pageUp { return PC98Key.rollDown }
            if usage == HIDUsage.pageDown { return PC98Key.rollUp }
        }
        if let code = Self.common[usage] {
            return code
        }
        switch layout {
        case .jis:
            if let code = Self.jis[usage] { return code }
        case .ansi, .iso:
            if let code = Self.ansi[usage] { return code }
        }
        if conversionKeys == .commandKeys {
            if usage == HIDUsage.leftGUI { return PC98Key.nfer }
            if usage == HIDUsage.rightGUI { return PC98Key.xfer }
        }
        return nil
    }

    /// Keys that are the same on every layout.
    static let common: [UInt16: UInt8] = {
        var map: [UInt16: UInt8] = [:]
        // Letters A...Z by HID order.
        let letters: [UInt8] = [
            0x1d, 0x2d, 0x2b, 0x1f, 0x12, 0x20, 0x21, 0x22, 0x17, 0x23, 0x24, 0x25, 0x2f, // A-M
            0x2e, 0x18, 0x19, 0x10, 0x13, 0x1e, 0x14, 0x16, 0x2c, 0x11, 0x2a, 0x15, 0x29, // N-Z
        ]
        for (i, code) in letters.enumerated() {
            map[HIDUsage.a + UInt16(i)] = code
        }
        // 1...9, 0.
        for i in 0..<10 {
            map[HIDUsage.digit1 + UInt16(i)] = PC98Key.digit1 + UInt8(i)
        }
        // F1...F10, then F11...F15 as vf1...vf5.
        for i in 0..<10 {
            map[HIDUsage.f1 + UInt16(i)] = PC98Key.f1 + UInt8(i)
        }
        map[HIDUsage.f11] = PC98Key.vf1
        map[HIDUsage.f12] = PC98Key.vf2
        map[HIDUsage.f13] = PC98Key.vf3
        map[HIDUsage.f14] = PC98Key.vf4
        map[HIDUsage.f15] = PC98Key.vf5

        map[HIDUsage.enter] = PC98Key.enter
        map[HIDUsage.escape] = PC98Key.escape
        map[HIDUsage.backspace] = PC98Key.backspace
        map[HIDUsage.tab] = PC98Key.tab
        map[HIDUsage.space] = PC98Key.space
        map[HIDUsage.minus] = PC98Key.minus
        map[HIDUsage.comma] = PC98Key.comma
        map[HIDUsage.period] = PC98Key.period
        map[HIDUsage.slash] = PC98Key.slash
        map[HIDUsage.semicolon] = PC98Key.semicolon

        map[HIDUsage.printScreen] = PC98Key.copy
        map[HIDUsage.pause] = PC98Key.stop
        map[HIDUsage.insert] = PC98Key.insert
        map[HIDUsage.home] = PC98Key.homeClear
        map[HIDUsage.pageUp] = PC98Key.rollUp
        map[HIDUsage.deleteForward] = PC98Key.delete
        map[HIDUsage.end] = PC98Key.help
        map[HIDUsage.pageDown] = PC98Key.rollDown
        map[HIDUsage.right] = PC98Key.right
        map[HIDUsage.left] = PC98Key.left
        map[HIDUsage.down] = PC98Key.down
        map[HIDUsage.up] = PC98Key.up

        // Keypad. Clear (Num Lock on PCs) is CLR.
        map[HIDUsage.numLockClear] = PC98Key.homeClear
        map[HIDUsage.keypadSlash] = PC98Key.keypadSlash
        map[HIDUsage.keypadAsterisk] = PC98Key.keypadAsterisk
        map[HIDUsage.keypadMinus] = PC98Key.keypadMinus
        map[HIDUsage.keypadPlus] = PC98Key.keypadPlus
        map[HIDUsage.keypadEnter] = PC98Key.enter
        let keypadDigits: [UInt8] = [
            PC98Key.keypad1, PC98Key.keypad2, PC98Key.keypad3,
            PC98Key.keypad4, PC98Key.keypad5, PC98Key.keypad6,
            PC98Key.keypad7, PC98Key.keypad8, PC98Key.keypad9,
        ]
        for (i, code) in keypadDigits.enumerated() {
            map[HIDUsage.keypad1 + UInt16(i)] = code
        }
        map[HIDUsage.keypad0] = PC98Key.keypad0
        map[HIDUsage.keypadPeriod] = PC98Key.keypadPeriod
        map[HIDUsage.keypadEquals] = PC98Key.keypadEquals
        map[HIDUsage.keypadComma] = PC98Key.keypadComma

        // Keys of Japanese PC keyboards (iPad and external keyboards).
        map[HIDUsage.international4] = PC98Key.xfer
        map[HIDUsage.international5] = PC98Key.nfer

        // Modifiers.
        map[HIDUsage.leftShift] = PC98Key.shift
        // As NP2kai for Windows (key106 table): 7Dh, which the core folds
        // into SHIFT; with XSHIFT, only this SHIFT latches.
        map[HIDUsage.rightShift] = PC98Key.rightShift
        map[HIDUsage.leftControl] = PC98Key.control
        map[HIDUsage.rightControl] = PC98Key.control
        map[HIDUsage.leftAlt] = PC98Key.graph
        map[HIDUsage.rightAlt] = PC98Key.graph
        return map
    }()

    /// JIS keyboards: the legends match the PC-98.
    static let jis: [UInt16: UInt8] = [
        HIDUsage.equals: PC98Key.caret,            // ^
        HIDUsage.international3: PC98Key.yen,      // ¥
        HIDUsage.leftBracket: PC98Key.at,          // @
        HIDUsage.rightBracket: PC98Key.leftBracket, // [
        HIDUsage.apostrophe: PC98Key.colon,        // :
        HIDUsage.backslash: PC98Key.rightBracket,  // ]
        HIDUsage.nonUSHash: PC98Key.rightBracket,  // ] (PC JIS keyboards)
        HIDUsage.international1: PC98Key.underscore, // _
        HIDUsage.lang1: PC98Key.xfer,              // かな
        HIDUsage.lang2: PC98Key.nfer,              // 英数
    ]

    /// ANSI and ISO keyboards (upstream SDL conventions).
    static let ansi: [UInt16: UInt8] = [
        HIDUsage.equals: PC98Key.caret,
        HIDUsage.grave: PC98Key.yen,
        HIDUsage.leftBracket: PC98Key.at,
        HIDUsage.rightBracket: PC98Key.leftBracket,
        HIDUsage.apostrophe: PC98Key.colon,
        HIDUsage.backslash: PC98Key.rightBracket,
        HIDUsage.nonUSHash: PC98Key.rightBracket,
        HIDUsage.nonUSBackslash: PC98Key.underscore, // ISO key left of Z
        HIDUsage.international1: PC98Key.underscore,
        HIDUsage.international3: PC98Key.yen,
        HIDUsage.lang1: PC98Key.xfer,
        HIDUsage.lang2: PC98Key.nfer,
    ]
}
