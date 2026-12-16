// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import Foundation
import Testing

/// The app's string catalogue (App/macOS/Localizable.xcstrings) is complete:
/// every string Xcode extracted has a Japanese translation with the same
/// format arguments, no entry is left over from removed code, and the
/// Japanese text follows the style guide's parentheses rule.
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

    /// Full-width parentheses around Japanese text; half-width ones only
    /// around Latin text such as a hardware model name ("ネットワーク(LGY-98)").
    @Test func japaneseParentheses() throws {
        let japaneseInside = /\([^()]*[\p{Script=Hiragana}\p{Script=Katakana}\p{Script=Han}][^()]*\)/
        let wrong = try Self.catalogue().compactMap(\.japanese).filter { $0.contains(japaneseInside) }.sorted()
        #expect(wrong.isEmpty, "half-width parentheses around Japanese text: \(wrong)")
    }
}
