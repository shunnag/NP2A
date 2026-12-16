//
// AcknowledgementsView.swift: shows the bundled third-party notices.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import SwiftUI

/// Renders THIRD-PARTY-NOTICES.md (headings, paragraphs and code blocks)
/// and lists the files in Notices/, shown unmodified.
struct AcknowledgementsView: View {
    @State private var blocks: [Block] = []
    @State private var noticeFiles: [URL] = []
    @State private var shownFile: URL?

    struct Block: Identifiable {
        enum Kind { case heading1, heading2, paragraph, code }
        let id: Int
        let kind: Kind
        let text: String
    }

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 12) {
                ForEach(blocks) { block in
                    switch block.kind {
                    case .heading1:
                        Text(block.text).font(.title.bold())
                    case .heading2:
                        Text(block.text).font(.title3.bold()).padding(.top, 8)
                    case .paragraph:
                        Text(markdown(block.text))
                    case .code:
                        Text(block.text)
                            .font(.system(.caption, design: .monospaced))
                            .textSelection(.enabled)
                            .padding(10)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .background(.quaternary.opacity(0.5), in: RoundedRectangle(cornerRadius: 6))
                    }
                }
                if !noticeFiles.isEmpty {
                    Text("Notices").font(.title3.bold()).padding(.top, 8)
                    ForEach(noticeFiles, id: \.self) { url in
                        Button(url.lastPathComponent) { shownFile = url }
                            .buttonStyle(.link)
                    }
                }
            }
            .textSelection(.enabled)
            .padding(24)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .frame(minWidth: 520, minHeight: 400)
        .task { load() }
        .sheet(item: $shownFile) { url in
            NoticeFileView(url: url)
        }
    }

    private func markdown(_ text: String) -> AttributedString {
        (try? AttributedString(markdown: text, options: .init(interpretedSyntax: .inlineOnlyPreservingWhitespace)))
            ?? AttributedString(text)
    }

    private func load() {
        guard let url = Bundle.main.url(forResource: "THIRD-PARTY-NOTICES", withExtension: "md"),
              let text = try? String(contentsOf: url, encoding: .utf8) else {
            blocks = [Block(id: 0, kind: .paragraph, text: String(localized: "The notices file is missing from this build."))]
            return
        }
        blocks = Self.parse(text)
        if let folder = Bundle.main.url(forResource: "Notices", withExtension: nil),
           let enumerator = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: [.isRegularFileKey]) {
            noticeFiles = enumerator.compactMap { $0 as? URL }
                .filter { (try? $0.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile) == true }
                .sorted { $0.path < $1.path }
        }
    }

    static func parse(_ text: String) -> [Block] {
        var blocks: [Block] = []
        var paragraph: [String] = []
        var code: [String]?
        func flushParagraph() {
            if !paragraph.isEmpty {
                blocks.append(Block(id: blocks.count, kind: .paragraph, text: paragraph.joined(separator: " ")))
                paragraph.removeAll()
            }
        }
        for line in text.components(separatedBy: "\n") {
            if line.hasPrefix("```") {
                if let lines = code {
                    blocks.append(Block(id: blocks.count, kind: .code, text: lines.joined(separator: "\n")))
                    code = nil
                } else {
                    flushParagraph()
                    code = []
                }
            } else if code != nil {
                code!.append(line)
            } else if line.hasPrefix("# ") {
                flushParagraph()
                blocks.append(Block(id: blocks.count, kind: .heading1, text: String(line.dropFirst(2))))
            } else if line.hasPrefix("## ") || line.hasPrefix("### ") {
                flushParagraph()
                blocks.append(Block(id: blocks.count, kind: .heading2, text: line.drop { $0 == "#" }.trimmingCharacters(in: .whitespaces)))
            } else if line.trimmingCharacters(in: .whitespaces).isEmpty {
                flushParagraph()
            } else {
                paragraph.append(line.trimmingCharacters(in: .whitespaces))
            }
        }
        flushParagraph()
        return blocks
    }
}

extension URL: @retroactive Identifiable {
    public var id: String { absoluteString }
}

/// One notice file, byte for byte (decoded as UTF-8 or Shift JIS).
struct NoticeFileView: View {
    let url: URL
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(alignment: .leading) {
            Text(url.lastPathComponent).font(.headline)
            ScrollView {
                Text(contents)
                    .font(.system(.body, design: .monospaced))
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            HStack {
                Spacer()
                Button("Done") { dismiss() }
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding()
        .frame(minWidth: 560, minHeight: 480)
    }

    private var contents: String {
        guard let data = try? Data(contentsOf: url) else { return "" }
        return String(data: data, encoding: .utf8) ?? String(data: data, encoding: .shiftJIS) ?? ""
    }
}
