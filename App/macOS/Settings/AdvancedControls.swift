//
// AdvancedControls.swift: the typed controls of the Advanced pane.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

/// The control for one setting, from its metadata (SettingInfo): a switch,
/// a menu of the values the core accepts, a number or hexadecimal field,
/// a byte list, a text field; the DIP switches as switches, the LCD
/// colours as colour wells.
struct AdvancedValueControl: View {
    let key: String
    let info: SettingInfo
    @Bindable var editor: MachineSettingsEditor
    /// The row's title: the controls' label (VoiceOver), the key is in the
    /// help.
    var title: String = ""

    private var label: String { title.isEmpty ? key : title }

    var body: some View {
        switch key {
        case "DIPswtch":
            DIPSwitchGrid(bytes: editor.bytes(key), kind: editor.kind)
        case "BG_COLOR", "FG_COLOR":
            ColorSettingField(value: editor.number(key), title: label)
        default:
            switch info.kind {
            case .bool:
                Toggle(label, isOn: editor.bool(key))
                    .labelsHidden()
            case .unsigned, .signed, .hex:
                if !info.choices.isEmpty {
                    Picker(label, selection: editor.number(key)) {
                        ForEach(info.choices.map { Int(clamping: $0) }, id: \.self) { value in
                            Text(verbatim: info.kind == .hex ? hexLabel(value, digits: info.size * 2) : "\(value)")
                                .tag(value)
                        }
                    }
                    .labelsHidden()
                    .fixedSize()
                } else if info.kind == .hex {
                    HStack(spacing: 4) {
                        TextField(label, value: clamped(editor.number(key)),
                                  format: HexFormat(digits: info.size * 2))
                            .labelsHidden()
                            .textFieldStyle(.roundedBorder)
                            .monospaced()
                            .multilineTextAlignment(.trailing)
                            .frame(width: CGFloat(info.size * 2) * 9 + 24)
                        Text(verbatim: "h")
                            .foregroundStyle(.secondary)
                    }
                } else {
                    TextField(label, value: clamped(editor.number(key)), format: .number.grouping(.never))
                        .labelsHidden()
                        .textFieldStyle(.roundedBorder)
                        .multilineTextAlignment(.trailing)
                        .frame(width: 90)
                }
            case .bytes:
                TextField(label, value: editor.bytes(key), format: ByteListFormat(count: info.size))
                    .labelsHidden()
                    .textFieldStyle(.roundedBorder)
                    .monospaced()
                    .frame(width: CGFloat(info.size) * 24 + 16)
            case .string:
                TextField(label, text: editor.text(key))
                    .labelsHidden()
                    .textFieldStyle(.roundedBorder)
                    .frame(width: 200)
            }
        }
    }

    /// Typed numbers beyond the setting's range snap to its ends.
    private func clamped(_ binding: Binding<Int>) -> Binding<Int> {
        let low = Int(clamping: info.minimum)
        let high = Int(clamping: info.maximum)
        return Binding(get: { binding.wrappedValue },
                       set: { binding.wrappedValue = min(max($0, low), high) })
    }
}

/// Hexadecimal numbers, in upper case and zero-padded as PC-98 manuals
/// write them (the field shows the h after it).
struct HexFormat: ParseableFormatStyle {
    let digits: Int

    var parseStrategy: Strategy { Strategy() }

    func format(_ value: Int) -> String {
        String(value, radix: 16, uppercase: true).leftPadded(to: digits)
    }

    struct Strategy: ParseStrategy {
        func parse(_ value: String) throws -> Int {
            var text = value.trimmingCharacters(in: .whitespaces).lowercased()
            if text.hasPrefix("0x") { text.removeFirst(2) }
            if text.hasSuffix("h") { text.removeLast() }
            guard !text.isEmpty, let number = Int(text, radix: 16) else {
                throw CocoaError(.formatting)
            }
            return number
        }
    }
}

/// A fixed number of bytes as hexadecimal pairs ("3E 63 7A").
struct ByteListFormat: ParseableFormatStyle {
    let count: Int

    var parseStrategy: Strategy { Strategy(count: count) }

    func format(_ value: [UInt8]) -> String {
        value.map { String($0, radix: 16, uppercase: true).leftPadded(to: 2) }.joined(separator: " ")
    }

    struct Strategy: ParseStrategy {
        let count: Int

        func parse(_ value: String) throws -> [UInt8] {
            let bytes = value.split(whereSeparator: { $0 == " " || $0 == "," }).map { UInt8($0, radix: 16) }
            guard bytes.count == count, bytes.allSatisfy({ $0 != nil }) else {
                throw CocoaError(.formatting)
            }
            return bytes.compactMap { $0 }
        }
    }
}

/// The DIP switches SW1-SW3, eight each, as on the machine: a switch is on
/// when its bit is 0 (bit 0 is switch 1), as the core reads them.
struct DIPSwitchGrid: View {
    @Binding var bytes: [UInt8]
    let kind: CoreKind

    var body: some View {
        Grid(alignment: .center, horizontalSpacing: 6, verticalSpacing: 4) {
            GridRow {
                Text(verbatim: "")
                ForEach(1...8, id: \.self) { number in
                    Text(verbatim: "\(number)")
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                }
            }
            ForEach(0..<min(bytes.count, 3), id: \.self) { bank in
                GridRow {
                    Text(verbatim: "SW\(bank + 1)")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                    ForEach(0..<8, id: \.self) { bit in
                        Toggle(isOn: isOn(bank, bit)) {
                            Text("SW\(bank + 1)-\(bit + 1)")
                        }
                        .toggleStyle(.checkbox)
                        .labelsHidden()
                        .settingsHelp(switchHelp(bank, bit))
                    }
                }
            }
        }
    }

    private func switchHelp(_ bank: Int, _ bit: Int) -> Text {
        switch (bank, bit) {
        case (2, 7) where kind == .pc9801:
            Text("SW3-8: checked for 80286, unchecked for V30 (640 KB).")
        case (2, 7):
            Text("SW3-8: leave checked to use extended memory. Unchecking it limits memory to 640 KB.")
        case (1, 5) where kind == .pc9821:
            Text("SW2-6: leave unchecked to use IDE.")
        default:
            Text("SW\(bank + 1)-\(bit + 1): checked is on")
        }
    }

    private func isOn(_ bank: Int, _ bit: Int) -> Binding<Bool> {
        Binding(get: { bank < bytes.count && bytes[bank] & (1 << bit) == 0 },
                set: { on in
                    guard bank < bytes.count else { return }
                    var copy = bytes
                    if on { copy[bank] &= ~UInt8(1 << bit) } else { copy[bank] |= UInt8(1 << bit) }
                    bytes = copy
                })
    }
}

/// An RRGGBB colour setting as a colour well and its hexadecimal value.
struct ColorSettingField: View {
    @Binding var value: Int
    var title: String = String(localized: "Color")

    var body: some View {
        HStack(spacing: 8) {
            Text(verbatim: String(value, radix: 16, uppercase: true).leftPadded(to: 6))
                .monospaced()
                .foregroundStyle(.secondary)
            ColorPicker(title, selection: color, supportsOpacity: false)
                .labelsHidden()
        }
    }

    private var color: Binding<Color> {
        Binding(get: {
            Color(.sRGB, red: Double((value >> 16) & 0xff) / 255, green: Double((value >> 8) & 0xff) / 255,
                  blue: Double(value & 0xff) / 255)
        }, set: { color in
            guard let rgb = NSColor(color).usingColorSpace(.sRGB) else { return }
            let r = Int((rgb.redComponent * 255).rounded())
            let g = Int((rgb.greenComponent * 255).rounded())
            let b = Int((rgb.blueComponent * 255).rounded())
            value = (min(max(r, 0), 255) << 16) | (min(max(g, 0), 255) << 8) | min(max(b, 0), 255)
        })
    }
}
