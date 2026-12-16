// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import Foundation
import Testing

/// The app's string catalogue (App/macOS/Localizable.xcstrings) is complete:
/// every string Xcode extracted has a Japanese translation with the same
/// format arguments, no entry is left over from removed code, and the
/// Japanese text follows the style guide's rules for parentheses and quotes.
@Suite struct LocalizationTests {
    struct Entry {
        var key: String
        var extractionState: String?
        var shouldTranslate: Bool
        var japanese: String?
        var japaneseState: String?
    }

    static func catalogue() throws -> [Entry] {
        let url = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
            .appendingPathComponent("App/macOS/Localizable.xcstrings")
        let data = try Data(contentsOf: url)
        let root = try #require(try JSONSerialization.jsonObject(with: data) as? [String: Any])
        #expect(root["sourceLanguage"] as? String == "en")
        let strings = try #require(root["strings"] as? [String: [String: Any]])
        return strings.map { key, value in
            let localizations = value["localizations"] as? [String: Any]
            let unit = (localizations?["ja"] as? [String: Any])?["stringUnit"] as? [String: Any]
            return Entry(key: key,
                         extractionState: value["extractionState"] as? String,
                         shouldTranslate: value["shouldTranslate"] as? Bool ?? true,
                         japanese: unit?["value"] as? String,
                         japaneseState: unit?["state"] as? String)
        }
    }

    /// The format arguments of a string, by position: "%@ and %lld" and
    /// "%2$lldと%1$@" both give ["@", "lld"].
    static func arguments(_ text: String) -> [String] {
        let pattern = /%(?:(\d+)\$)?([-+ #0]*\d*(?:\.\d+)?)(lld|ld|llu|lu|hhd|hd|d|u|x|X|@|f|g|e|s|c|%)/
        var positional: [Int: String] = [:]
        var sequential: [String] = []
        for match in text.matches(of: pattern) {
            let type = String(match.output.3)
            if type == "%" { continue }
            if let position = match.output.1.flatMap({ Int($0) }) {
                positional[position] = type
            } else {
                sequential.append(type)
            }
        }
        if positional.isEmpty { return sequential }
        return positional.keys.sorted().map { positional[$0]! } + sequential
    }

    @Test func nothingStale() throws {
        let stale = try Self.catalogue().filter { $0.extractionState == "stale" }.map(\.key).sorted()
        #expect(stale.isEmpty, "entries no code uses: \(stale)")
    }

    @Test func everyStringHasJapanese() throws {
        let entries = try Self.catalogue().filter { $0.shouldTranslate && $0.extractionState != "stale" }
        // "machine_translated" counts: it is shown like "translated" and
        // only marks the text for a reviewer.
        let done: Set<String?> = ["translated", "machine_translated"]
        let missing = entries.filter { ($0.japanese ?? "").isEmpty || !done.contains($0.japaneseState) }
            .map(\.key).sorted()
        #expect(missing.isEmpty, "no Japanese: \(missing)")
    }

    @Test func formatArgumentsMatch() throws {
        for entry in try Self.catalogue() {
            guard let japanese = entry.japanese else { continue }
            #expect(Self.arguments(japanese) == Self.arguments(entry.key),
                    "format arguments differ: \(entry.key) → \(japanese)")
        }
        #expect(Self.arguments("%2$lldと%1$@") == ["@", "lld"])
        #expect(Self.arguments("%@ and %lld%%") == ["@", "lld"])
    }

    /// One rule for the whole catalogue: full-width parentheses in Japanese
    /// text, whatever they hold (also hardware model names:
    /// "ネットワーク（LGY-98）"), so that one sheet never mixes the two.
    @Test func japaneseParentheses() throws {
        let wrong = try Self.catalogue().compactMap(\.japanese).filter { $0.contains("(") || $0.contains(")") }.sorted()
        #expect(wrong.isEmpty, "half-width parentheses in Japanese text: \(wrong)")
    }

    /// Menu paths in Japanese are 「設定」>「デバイス」, with word joiners
    /// (U+2060) around the > so that a line never breaks inside the path
    /// (it broke before the >, which then started a line).
    @Test func japaneseMenuPaths() throws {
        let wrong = try Self.catalogue().compactMap(\.japanese).filter { text in
            text.contains(">") && text.replacingOccurrences(of: "」\u{2060}>\u{2060}「", with: "").contains(">")
        }.sorted()
        #expect(wrong.isEmpty, "menu paths that can break: \(wrong)")
    }

    /// Quoted names and terms are in 「」 in Japanese, not in quotation marks.
    @Test func japaneseQuotes() throws {
        let marks: Set<Character> = ["“", "”", "‘", "’", "\""]
        let wrong = try Self.catalogue().compactMap(\.japanese).filter { $0.contains(where: marks.contains) }.sorted()
        #expect(wrong.isEmpty, "quotation marks in Japanese text: \(wrong)")
    }
}
