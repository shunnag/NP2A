//
// SettingValue.swift: the text form of the core's setting values.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// Parses and formats setting values as np2a_setting_get writes them
/// (format_value in Sources/NP2Core/port/np2a_ini.c), so that values the app
/// writes compare equal to values the core reports: "true" and "false",
/// decimal numbers, lower-case hexadecimal padded to the setting's width,
/// and space-separated two-digit hexadecimal bytes. The format of a key is
/// the same in both machine types (CoreCatalog.sharedInfo).
public enum SettingValue {
    /// value in the core's format for key; a value that does not parse is
    /// returned unchanged (np2a_setting_set rejects it).
    public static func normalized(_ value: String, for key: String) -> String {
        guard let info = CoreCatalog.sharedInfo(key) else { return value }
        let trimmed = value.trimmingCharacters(in: .whitespaces)
        switch info.kind {
        case .bool:
            switch trimmed.lowercased() {
            case "true", "1", "yes", "on": return "true"
            case "false", "0", "no", "off": return "false"
            default: return value
            }
        case .unsigned, .signed, .hex:
            guard let n = number(trimmed, for: key) else { return value }
            return format(number: n, for: key)
        case .bytes:
            let parts = trimmed.split(whereSeparator: { $0 == " " || $0 == "\t" })
            let bytes = parts.compactMap { UInt8($0, radix: 16) }
            return bytes.count == parts.count ? format(bytes: bytes) : value
        case .string:
            return value
        }
    }

    /// The number a value of key holds (hexadecimal for HEX settings).
    public static func number(_ value: String, for key: String) -> Int? {
        let trimmed = value.trimmingCharacters(in: .whitespaces)
        if CoreCatalog.sharedInfo(key)?.kind == .hex {
            return UInt64(trimmed, radix: 16).map { Int(truncatingIfNeeded: $0) }
        }
        return Int(trimmed)
    }

    /// A number in the format of key: decimal, or hexadecimal padded to the
    /// setting's width.
    public static func format(number: Int, for key: String) -> String {
        guard let info = CoreCatalog.sharedInfo(key), info.kind == .hex else { return String(number) }
        let digits = String(UInt64(truncatingIfNeeded: number), radix: 16)
        let width = max(info.size * 2, 1)
        return digits.count >= width ? digits : String(repeating: "0", count: width - digits.count) + digits
    }

    /// A value of key, other than value, that a machine type's core takes:
    /// the other boolean, another choice, the next number in its range,
    /// another first byte, another text; nil for a key the core lacks. For
    /// tests and the self-test, which change every setting of a pane.
    public static func alternative(to value: String, for key: String, kind: CoreKind) -> String? {
        guard let info = CoreCatalog(kind).info(key) else { return nil }
        if key == "pc_model" {
            return value.uppercased() == "VM" ? "VX" : "VM"
        }
        switch info.kind {
        case .bool:
            return normalized(value, for: key) == "true" ? "false" : "true"
        case .string:
            let text = value == "NP2A" ? "NP2B" : "NP2A"
            return info.size >= text.utf8.count ? text : nil
        case .bytes:
            var list = bytes(value)
            guard !list.isEmpty else { return nil }
            let low = UInt8(clamping: info.minimum), high = UInt8(clamping: info.maximum)
            list[0] = list[0] < high ? list[0] + 1 : (list[0] > low ? list[0] - 1 : list[0])
            return format(bytes: list)
        case .unsigned, .signed, .hex:
            guard let n = number(value, for: key) else { return nil }
            if !info.choices.isEmpty {
                return info.choices.first { Int(truncatingIfNeeded: $0) != n }
                    .map { format(number: Int(truncatingIfNeeded: $0), for: key) }
            }
            let high = info.maximum > UInt64(Int.max) ? Int.max : Int(info.maximum)
            let next = n < high ? n + 1 : n - 1
            return Int64(next) >= info.minimum ? format(number: next, for: key) : nil
        }
    }

    /// The bytes of a byte list value.
    public static func bytes(_ value: String) -> [UInt8] {
        value.split(whereSeparator: { $0 == " " || $0 == "\t" }).compactMap { UInt8($0, radix: 16) }
    }

    /// Bytes as a byte list value.
    public static func format(bytes: [UInt8]) -> String {
        bytes.map { $0 < 16 ? "0" + String($0, radix: 16) : String($0, radix: 16) }.joined(separator: " ")
    }
}
