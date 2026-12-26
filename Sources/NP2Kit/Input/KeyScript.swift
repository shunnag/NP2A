//
// KeyScript.swift: scripted keyboard and mouse input for unattended runs.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// PC-98 key names for scripts (np2a-headless --keys, NP2A --selftest
/// --keys). Names are case-insensitive.
public enum PC98KeyNames {
    /// Every named key. Letters and digits are their own names ("A", "7").
    public static let table: [String: UInt8] = {
        var names: [String: UInt8] = [
            "ESC": 0x00, "ESCAPE": 0x00,
            "MINUS": 0x0b, "CARET": 0x0c, "YEN": 0x0d,
            "BS": 0x0e, "BACKSPACE": 0x0e, "TAB": 0x0f,
            "AT": 0x1a, "LBRACKET": 0x1b, "RETURN": 0x1c, "ENTER": 0x1c,
            "SEMICOLON": 0x26, "COLON": 0x27, "RBRACKET": 0x28,
            "COMMA": 0x30, "PERIOD": 0x31, "SLASH": 0x32, "UNDERSCORE": 0x33,
            "SPACE": 0x34, "XFER": 0x35, "ROLLUP": 0x36, "ROLLDOWN": 0x37,
            "INS": 0x38, "INSERT": 0x38, "DEL": 0x39, "DELETE": 0x39,
            "UP": 0x3a, "LEFT": 0x3b, "RIGHT": 0x3c, "DOWN": 0x3d,
            "HOME": 0x3e, "HOMECLR": 0x3e, "CLR": 0x3e, "HELP": 0x3f,
            "KPMINUS": 0x40, "KPSLASH": 0x41, "KPASTERISK": 0x45, "KPPLUS": 0x49,
            "KPEQUALS": 0x4d, "KPCOMMA": 0x4f, "KPPERIOD": 0x50,
            "NFER": 0x51, "STOP": 0x60, "COPY": 0x61,
            "SHIFT": 0x70, "CAPS": 0x71, "KANA": 0x72, "GRPH": 0x73, "CTRL": 0x74,
        ]
        for (i, letter) in "QWERTYUIOP".enumerated() { names[String(letter)] = 0x10 + UInt8(i) }
        for (i, letter) in "ASDFGHJKL".enumerated() { names[String(letter)] = 0x1d + UInt8(i) }
        for (i, letter) in "ZXCVBNM".enumerated() { names[String(letter)] = 0x29 + UInt8(i) }
        for digit in 1...9 { names[String(digit)] = UInt8(digit) }
        names["0"] = 0x0a
        for n in 1...10 { names["F\(n)"] = PC98Key.function(n) }
        for n in 1...5 { names["VF\(n)"] = PC98Key.vf(n) }
        let keypad: [(String, UInt8)] = [("7", 0x42), ("8", 0x43), ("9", 0x44), ("4", 0x46), ("5", 0x47),
                                         ("6", 0x48), ("1", 0x4a), ("2", 0x4b), ("3", 0x4c), ("0", 0x4e)]
        for (digit, code) in keypad { names["KP" + digit] = code }
        return names
    }()

    /// The code of a key name or of a raw code "0xNN" (0x00...0x7f).
    public static func code(for name: String) -> UInt8? {
        let upper = name.uppercased()
        if upper.hasPrefix("0X"), let value = UInt8(upper.dropFirst(2), radix: 16), value < 0x80 {
            return value
        }
        return table[upper]
    }
}

/// A parse error of a key or mouse script.
public struct ScriptError: Error, Equatable, CustomStringConvertible {
    public var description: String
    public init(_ description: String) { self.description = description }
}

/// Scripted key strokes: a comma-separated list of FRAME:KEY[+HOLD], for
/// example "600:RETURN,900:DOWN,905:z+40". FRAME is the number of frames
/// run when the key goes down, KEY a PC-98 key name (PC98KeyNames) or a raw
/// code 0xNN, HOLD the frames it stays down (default 6).
public struct KeyScript: Sendable, Equatable {
    public struct Event: Sendable, Equatable {
        public var frame: UInt64
        public var code: UInt8
        public var hold: UInt64
        public var name: String
        public init(frame: UInt64, code: UInt8, hold: UInt64 = KeyScript.defaultHold, name: String = "") {
            self.frame = frame
            self.code = code
            self.hold = hold
            self.name = name
        }

        // Text scripts reject an out-of-range release. Events built by
        // callers may run past the last frame representable by a cursor.
        fileprivate var releaseFrame: UInt64 { frame + min(hold, UInt64.max - frame) }
    }

    /// A press or release at a frame.
    public struct Step: Sendable, Equatable {
        public var frame: UInt64
        public var code: UInt8
        public var isDown: Bool
        public init(frame: UInt64, code: UInt8, isDown: Bool) {
            self.frame = frame
            self.code = code
            self.isDown = isDown
        }
    }

    public static let defaultHold: UInt64 = 6

    /// The events in frame order.
    public private(set) var events: [Event]

    public init(events: [Event]) {
        self.events = events.sorted { $0.frame < $1.frame }
    }

    public init(_ text: String) throws {
        var events: [Event] = []
        for item in text.split(separator: ",", omittingEmptySubsequences: true) {
            let entry = item.trimmingCharacters(in: .whitespaces)
            if entry.isEmpty { continue }
            let parts = entry.split(separator: ":", omittingEmptySubsequences: false)
            guard parts.count == 2, let frame = UInt64(parts[0].trimmingCharacters(in: .whitespaces)) else {
                throw ScriptError("\"\(entry)\": expected FRAME:KEY[+HOLD]")
            }
            var key = parts[1].trimmingCharacters(in: .whitespaces)
            var hold = Self.defaultHold
            if let plus = key.lastIndex(of: "+"), plus != key.startIndex {
                guard let value = UInt64(key[key.index(after: plus)...]), value > 0 else {
                    throw ScriptError("\"\(entry)\": the hold time must be a positive number of frames")
                }
                hold = value
                key = String(key[..<plus])
            }
            guard hold <= UInt64.max - frame else {
                throw ScriptError("\"\(entry)\": key release frame out of range")
            }
            guard let code = PC98KeyNames.code(for: key) else {
                throw ScriptError("\"\(entry)\": unknown key \"\(key)\"")
            }
            events.append(Event(frame: frame, code: code, hold: hold, name: key.uppercased()))
        }
        self.init(events: events)
    }

    public var isEmpty: Bool { events.isEmpty }

    /// Presses and releases in frame order; at the same frame releases come
    /// first, so that "600:A,606:A" types A twice.
    public var steps: [Step] {
        let all = events.flatMap { [Step(frame: $0.frame, code: $0.code, isDown: true),
                                    Step(frame: $0.releaseFrame, code: $0.code, isDown: false)] }
        return all.enumerated().sorted { a, b in
            if a.element.frame != b.element.frame { return a.element.frame < b.element.frame }
            if a.element.isDown != b.element.isDown { return !a.element.isDown }
            return a.offset < b.offset
        }.map(\.element)
    }

    /// The last frame at which something happens.
    public var lastFrame: UInt64 { events.map { $0.releaseFrame }.max() ?? 0 }

    /// Hands out the steps that are due as frames run.
    public struct Cursor: Sendable {
        public let steps: [Step]
        public private(set) var position = 0

        public init(_ script: KeyScript) {
            steps = script.steps
        }

        /// The steps not yet taken whose frame is at most frame (call with
        /// the number of frames run so far, before running the next one).
        public mutating func take(through frame: UInt64) -> ArraySlice<Step> {
            let start = position
            while position < steps.count, steps[position].frame <= frame {
                position += 1
            }
            return steps[start..<position]
        }

        public var isFinished: Bool { position == steps.count }
    }
}

/// Scripted mouse input: a comma-separated list of FRAME:DX/DY (move by a
/// delta in mickeys), FRAME:@X/Y (seamless position, 0...65535 per axis)
/// and FRAME:L[+HOLD] or FRAME:R[+HOLD] (hold a button,
/// default 6 frames).
public struct MouseScript: Sendable, Equatable {
    public enum Action: Sendable, Equatable {
        case move(dx: Int32, dy: Int32)
        case position(x: UInt16, y: UInt16)
        case left(Bool)
        case right(Bool)
    }

    public struct Step: Sendable, Equatable {
        public var frame: UInt64
        public var action: Action
        public init(frame: UInt64, action: Action) {
            self.frame = frame
            self.action = action
        }
    }

    public private(set) var steps: [Step]

    /// The steps not yet taken whose frame is at most frame.
    public func steps(from position: inout Int, through frame: UInt64) -> ArraySlice<Step> {
        let start = position
        while position < steps.count, steps[position].frame <= frame {
            position += 1
        }
        return steps[start..<position]
    }

    public init(_ text: String) throws {
        var steps: [Step] = []
        for item in text.split(separator: ",", omittingEmptySubsequences: true) {
            let entry = item.trimmingCharacters(in: .whitespaces)
            if entry.isEmpty { continue }
            let parts = entry.split(separator: ":", omittingEmptySubsequences: false)
            guard parts.count == 2, let frame = UInt64(parts[0].trimmingCharacters(in: .whitespaces)) else {
                throw ScriptError("\"\(entry)\": expected FRAME:DX/DY, FRAME:@X/Y or FRAME:L|R[+HOLD]")
            }
            let action = parts[1].trimmingCharacters(in: .whitespaces).uppercased()
            if let slash = action.firstIndex(of: "/") {
                if action.hasPrefix("@") {
                    guard let x = UInt16(action[..<slash].dropFirst()),
                          let y = UInt16(action[action.index(after: slash)...]) else {
                        throw ScriptError("\"\(entry)\": expected @X/Y with coordinates in 0...65535")
                    }
                    steps.append(Step(frame: frame, action: .position(x: x, y: y)))
                    continue
                }
                guard let dx = Int32(action[..<slash]), let dy = Int32(action[action.index(after: slash)...]) else {
                    throw ScriptError("\"\(entry)\": expected DX/DY")
                }
                steps.append(Step(frame: frame, action: .move(dx: dx, dy: dy)))
                continue
            }
            var button = action
            var hold = KeyScript.defaultHold
            if let plus = action.firstIndex(of: "+") {
                guard let value = UInt64(action[action.index(after: plus)...]), value > 0 else {
                    throw ScriptError("\"\(entry)\": the hold time must be a positive number of frames")
                }
                hold = value
                button = String(action[..<plus])
            }
            guard hold <= UInt64.max - frame else {
                throw ScriptError("\"\(entry)\": button release frame out of range")
            }
            switch button {
            case "L":
                steps.append(Step(frame: frame, action: .left(true)))
                steps.append(Step(frame: frame + hold, action: .left(false)))
            case "R":
                steps.append(Step(frame: frame, action: .right(true)))
                steps.append(Step(frame: frame + hold, action: .right(false)))
            default:
                throw ScriptError("\"\(entry)\": unknown mouse action \"\(button)\"")
            }
        }
        self.steps = steps.enumerated().sorted { a, b in
            a.element.frame != b.element.frame ? a.element.frame < b.element.frame : a.offset < b.offset
        }.map(\.element)
    }

    /// Feed only the guest. Finish even when a script is interrupted with
    /// a held button or an active absolute pointer.
    public struct Cursor: Sendable {
        private let script: MouseScript?
        private var left = false, right = false, absolute = false
        public private(set) var sent = 0

        public init(_ script: MouseScript?) { self.script = script }

        public mutating func send(through frame: UInt64) {
            send(through: frame, move: EmulatorCore.mouseMove, position: EmulatorCore.mousePosition,
                 buttons: EmulatorCore.mouseButtons)
        }

        mutating func send(through frame: UInt64, move: (Int32, Int32) -> Void,
                           position: ((x: UInt16, y: UInt16)?) -> Void, buttons: (Bool, Bool) -> Void) {
            for step in script?.steps(from: &sent, through: frame) ?? [] {
                switch step.action {
                case .move(let dx, let dy):
                    if absolute {
                        // Leaving seamless mode releases the core's mouse buttons.
                        position(nil)
                        absolute = false
                        if left || right { buttons(left, right) }
                    }
                    move(dx, dy)
                case .position(let x, let y):
                    absolute = true
                    position((x, y))
                case .left(let down):
                    left = down
                    buttons(left, right)
                case .right(let down):
                    right = down
                    buttons(left, right)
                }
            }
        }

        public mutating func finish() {
            if left || right { EmulatorCore.mouseButtons(left: false, right: false) }
            if absolute { EmulatorCore.mousePosition(nil) }
            left = false
            right = false
            absolute = false
        }
    }
}

extension KeyMapping {
    /// A HID usage that this mapping turns into code (the lowest one when
    /// several do), or nil when no host key produces it.
    public func hidUsage(forPC98Code code: UInt8) -> UInt16? {
        (UInt16(0)...UInt16(0xe7)).first { pc98Code(forHIDUsage: $0) == code }
    }
}
