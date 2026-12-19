//
// SoundFontRows.swift: the two SoundFont sources, shared by both machines.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

struct SoundFontRows: View {
    let model: AppModel
    let midi: MIDIDisplay
    @State private var showLicense = false
    @State private var confirmDelete = false

    private var store: SoundFontStore { model.soundFonts }
    private var busy: Bool { model.isChangingSoundFont || model.soundFontProgress != nil }

    var body: some View {
        HStack {
            choice(.standard, title: "Standard SoundFont", file: StandardSoundFont.fileName)
            if let notice = store.standard.notice {
                Button("FluidR3 license", systemImage: "info.circle") { showLicense = true }
                    .labelStyle(.iconOnly)
                    .buttonStyle(.borderless)
                    .settingsHelp(Text("FluidR3 license"))
                    .sheet(isPresented: $showLicense) { NoticeFileView(url: notice) }
            }
            Spacer()
            if store.source == .standard && store.hasStandard && !busy { activeDetail }
            standardControls
        }
        HStack {
            let path = store.customPath
            choice(.custom, title: "Custom SoundFont",
                   file: path.isEmpty ? String(localized: "None") : URL(fileURLWithPath: path).lastPathComponent)
                .help(path)
            Spacer()
            if store.source == .custom && !busy { activeDetail }
            Button("Choose…") { chooseFile() }
                .settingsHelp(Text("Choose an uncompressed SoundFont 2 (.sf2) file of your own."))
            if store.source == .custom && !path.isEmpty {
                Button("Remove", systemImage: "xmark.circle") { Task { await model.removeSoundFont() } }
                    .labelStyle(.iconOnly)
                    .buttonStyle(.borderless)
                    .settingsHelp(Text("Removes the SoundFont from both modes. The file stays on your Mac."))
            }
        }
        .disabled(busy)
    }

    /// Only an installed bank can be checked. Before downloading, show the
    /// name at full contrast with the Download button as the sole action.
    @ViewBuilder
    private func choice(_ source: SoundFontStore.Source, title: LocalizedStringKey, file: String) -> some View {
        let selected = source == store.source && store.isChosen
        let missing = source == .standard ? !store.hasStandard : store.customPath.isEmpty
        let label = HStack(spacing: 8) {
            Image(systemName: selected ? "checkmark.circle.fill" : missing ? "circle.dashed" : "circle")
                .foregroundStyle(selected ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
                .font(.title3)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                Text(verbatim: file)
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
            }
        }
        .contentShape(Rectangle())
        .accessibilityElement(children: .combine)
        .accessibilityAddTraits(selected ? .isSelected : [])
        if missing || (selected && midi.state == .loaded) {
            label
        } else {
            Button {
                Task { await model.selectSoundFont(source) }
            } label: {
                label
            }
            .buttonStyle(.plain)
            .disabled(busy)
        }
    }

    @ViewBuilder
    private var standardControls: some View {
        if let progress = model.soundFontProgress {
            switch progress {
            case let .downloading(mirror, received, total):
                let fraction = Double(received) / Double(total)
                ProgressView(value: fraction)
                    .progressViewStyle(.linear)
                    .frame(width: 112)
                    .accessibilityLabel("Downloading SoundFont")
                    .help(mirror.url.host() ?? "")
                Text(fraction, format: .percent.precision(.fractionLength(0)))
                    .monospacedDigit()
                    .frame(minWidth: 40, alignment: .trailing)
            case .verifying:
                ProgressView().controlSize(.small)
                Text("Verifying…")
            }
            Button("Cancel") { model.soundFontDownload?.cancel() }
                .disabled(model.isChangingSoundFont)
        } else if store.hasStandard {
            Button("Delete download…", systemImage: "trash") { confirmDelete = true }
                .buttonStyle(.borderless)
                .labelStyle(.iconOnly)
                .settingsHelp(Text("Delete the downloaded SoundFont from this Mac."))
                .disabled(busy)
                .confirmationDialog("Delete the downloaded SoundFont?", isPresented: $confirmDelete) {
                    Button("Delete", role: .destructive) { Task { await model.deleteStandardSoundFont() } }
                } message: {
                    Text("You can download FluidR3 again. Your own SoundFont will be kept.")
                }
        } else {
            let size = ByteCountFormatter.string(fromByteCount: StandardSoundFont.Mirror.soba.bytes, countStyle: .file)
            Button("Download (\(size))", systemImage: "arrow.down.circle") { model.downloadStandardSoundFont() }
                .settingsHelp(Text("Download and use FluidR3 in both modes. Your own SoundFont will be remembered."))
                .disabled(busy)
        }
    }

    private func chooseFile() {
        model.chooseSoundFont(from: SettingsWindowLayout.shared.window)
    }

    @ViewBuilder
    private var activeDetail: some View {
        if let detail = soundFontDetail(midi) {
            Text(detail)
                .font(.callout)
                .foregroundStyle(.secondary)
                .lineLimit(1)
                .truncationMode(.middle)
                .help(detail)
        }
    }

    /// The SoundFont's own title and its size.
    private func soundFontDetail(_ midi: MIDIDisplay) -> String? {
        let size = midi.fileSize.map { ByteCountFormatter.string(fromByteCount: Int64(clamping: $0), countStyle: .file) }
        switch (midi.state == .loaded && !midi.title.isEmpty ? midi.title : nil, size) {
        case let (title?, size?):
            return String(localized: "\(title), \(size)", comment: "SoundFont row. Arguments: the SoundFont's title, its file size")
        case let (title?, nil): return title
        case let (nil, size?): return size
        case (nil, nil): return nil
        }
    }
}
