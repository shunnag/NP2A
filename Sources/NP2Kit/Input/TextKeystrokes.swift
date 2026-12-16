//
// TextKeystrokes.swift: typing text on the PC-98 keyboard (paste).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// Converts text to PC-98 key strokes, for pasting. Only printable ASCII,
/// newlines and tabs are typed; other characters are skipped. The PC-98
/// keyboard has the JIS layout, so for example " is Shift+2 and * is
/// Shift+:.
public enum TextKeystrokes {
    public struct Stroke: Sendable, Equatable {
        public var code: UInt8
        public var shift: Bool
        public init(code: UInt8, shift: Bool) {
            self.code = code
            self.shift = shift
        }
    }

    public static func strokes(for text: String) -> [Stroke] {
        var strokes: [Stroke] = []
        var previousWasCR = false
        for scalar in text.unicodeScalars {
            if scalar == "\n" && previousWasCR {
                previousWasCR = false
                continue
            }
            previousWasCR = scalar == "\r"
            if let stroke = stroke(for: scalar) {
                strokes.append(stroke)
            }
        }
        return strokes
    }

    public static func stroke(for scalar: Unicode.Scalar) -> Stroke? {
        switch scalar {
        case "\n", "\r": return Stroke(code: PC98Key.enter, shift: false)
        case "\t": return Stroke(code: PC98Key.tab, shift: false)
        case " ": return Stroke(code: PC98Key.space, shift: false)
        default: break
        }
        if let code = letters[scalar] {
            return Stroke(code: code, shift: false)
        }
        let upper = Unicode.Scalar(scalar.value + 0x20).flatMap { letters[$0] }
        if ("A"..."Z").contains(scalar), let code = upper {
            return Stroke(code: code, shift: true)
        }
        return symbols[scalar]
    }

    private static let letters: [Unicode.Scalar: UInt8] = {
        let order: [(Unicode.Scalar, UInt8)] = [
            ("q", 0x10), ("w", 0x11), ("e", 0x12), ("r", 0x13), ("t", 0x14), ("y", 0x15), ("u", 0x16),
            ("i", 0x17), ("o", 0x18), ("p", 0x19), ("a", 0x1d), ("s", 0x1e), ("d", 0x1f), ("f", 0x20),
            ("g", 0x21), ("h", 0x22), ("j", 0x23), ("k", 0x24), ("l", 0x25), ("z", 0x29), ("x", 0x2a),
            ("c", 0x2b), ("v", 0x2c), ("b", 0x2d), ("n", 0x2e), ("m", 0x2f),
        ]
        return Dictionary(uniqueKeysWithValues: order)
    }()

    private static let symbols: [Unicode.Scalar: Stroke] = {
        func plain(_ code: UInt8) -> Stroke { Stroke(code: code, shift: false) }
        func shifted(_ code: UInt8) -> Stroke { Stroke(code: code, shift: true) }
        var map: [Unicode.Scalar: Stroke] = [:]
        for (i, digit) in "1234567890".unicodeScalars.enumerated() {
            map[digit] = plain(PC98Key.digit1 + UInt8(i))
        }
        for (i, symbol) in "!\"#$%&'()".unicodeScalars.enumerated() {
            map[symbol] = shifted(PC98Key.digit1 + UInt8(i))
        }
        map["-"] = plain(PC98Key.minus)
        map["="] = shifted(PC98Key.minus)
        map["^"] = plain(PC98Key.caret)
        map["~"] = shifted(PC98Key.caret)
        map["\\"] = plain(PC98Key.yen)
        map["|"] = shifted(PC98Key.yen)
        map["@"] = plain(PC98Key.at)
        map["`"] = shifted(PC98Key.at)
        map["["] = plain(PC98Key.leftBracket)
        map["{"] = shifted(PC98Key.leftBracket)
        map[";"] = plain(PC98Key.semicolon)
        map["+"] = shifted(PC98Key.semicolon)
        map[":"] = plain(PC98Key.colon)
        map["*"] = shifted(PC98Key.colon)
        map["]"] = plain(PC98Key.rightBracket)
        map["}"] = shifted(PC98Key.rightBracket)
        map[","] = plain(PC98Key.comma)
        map["<"] = shifted(PC98Key.comma)
        map["."] = plain(PC98Key.period)
        map[">"] = shifted(PC98Key.period)
        map["/"] = plain(PC98Key.slash)
        map["?"] = shifted(PC98Key.slash)
        map["_"] = shifted(PC98Key.underscore)
        return map
    }()
}

extension KeyboardController {
    /// Types text into the guest, one key stroke at a time.
    public func type(_ text: String, strokeDuration: Duration = .milliseconds(40)) async {
        for stroke in TextKeystrokes.strokes(for: text) {
            if Task.isCancelled { break }
            await tap(stroke.code, modifiers: stroke.shift ? [PC98Key.shift] : [], holdFor: strokeDuration)
            try? await Task.sleep(for: strokeDuration)
        }
    }
}
