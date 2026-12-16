//
// NewDiskSheet.swift: creating blank disk images.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI
import UniformTypeIdentifiers

struct NewDiskSheet: View {
    let model: AppModel
    @Environment(\.dismiss) private var dismiss

    nonisolated enum Kind: Hashable, Sendable { case floppy, hardDisk }

    @State private var kind: Kind
    @State private var floppyFormat = NewFloppyFormat.d88_2HD
    @State private var hardDiskFormat = NewHardDiskFormat.nhd
    @State private var sizeMB = 40
    @State private var label = ""
    @State private var insertAfterCreating = true
    @State private var isCreating = false

    init(model: AppModel) {
        self.model = model
        _kind = State(initialValue: model.newDiskKind)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("New Disk Image")
                .font(.headline)
            Form {
                Picker("Type", selection: $kind) {
                    Text("Floppy Disk").tag(Kind.floppy)
                    Text("Hard Disk").tag(Kind.hardDisk)
                }
                .pickerStyle(.segmented)
                if kind == .floppy {
                    Picker("Format", selection: $floppyFormat) {
                        Text("2HD (1.25 MB), D88").tag(NewFloppyFormat.d88_2HD)
                        Text("2DD (640 KB), D88").tag(NewFloppyFormat.d88_2DD)
                        Text("2HD (1.25 MB), raw").tag(NewFloppyFormat.raw2HD)
                        Text("1.44 MB, raw").tag(NewFloppyFormat.raw144)
                    }
                    TextField("Disk label", text: $label)
                        .disabled(floppyFormat == .raw2HD || floppyFormat == .raw144)
                    Toggle("Insert into the first empty drive", isOn: $insertAfterCreating)
                } else {
                    Picker("Format", selection: $hardDiskFormat) {
                        Text("NHD (T98-Next)").tag(NewHardDiskFormat.nhd)
                        Text("HDI (Anex86)").tag(NewHardDiskFormat.hdi)
                        Text("THD (T98)").tag(NewHardDiskFormat.thd)
                        Text("VHD (T98-Next)").tag(NewHardDiskFormat.vhd)
                    }
                    let range = hardDiskFormat.sizeRange
                    Stepper(value: $sizeMB, in: range, step: sizeMB >= 100 ? 10 : 1) {
                        LabeledContent("Size", value: "\(sizeMB) MB")
                    }
                    Text("Sizes from \(range.lowerBound) to \(range.upperBound) MB.")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                    Toggle("Attach as IDE #0 (primary master; takes effect after a reset)", isOn: $insertAfterCreating)
                }
            }
            .formStyle(.grouped)
            HStack {
                Spacer()
                Button("Cancel", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button("Create…") { create() }
                    .keyboardShortcut(.defaultAction)
                    .disabled(isCreating)
            }
        }
        .padding()
        .frame(width: 440)
        .onChange(of: hardDiskFormat) { _, format in
            sizeMB = min(max(sizeMB, format.sizeRange.lowerBound), format.sizeRange.upperBound)
        }
    }

    private func create() {
        let panel = NSSavePanel()
        let ext = kind == .floppy ? floppyFormat.fileExtension : hardDiskFormat.fileExtension
        panel.nameFieldStringValue = String(localized: "New Disk") + "." + ext
        if let type = UTType(filenameExtension: ext, conformingTo: .data) {
            panel.allowedContentTypes = [type]
        }
        guard panel.runModal() == .OK, let url = panel.url else { return }
        isCreating = true
        let isFloppy = kind == .floppy
        let floppyFormat = floppyFormat
        let hardDiskFormat = hardDiskFormat
        let sizeMB = sizeMB
        let label = label
        let insert = insertAfterCreating
        Task {
            do {
                try await Task.detached {
                    if isFloppy {
                        try EmulatorCore.createFloppy(at: url, format: floppyFormat, label: label)
                    } else {
                        try EmulatorCore.createHardDisk(at: url, format: hardDiskFormat, sizeMB: sizeMB)
                    }
                }.value
                if insert {
                    if isFloppy {
                        model.insertFloppy(url, drive: model.firstEmptyDrive())
                    } else {
                        model.attachHardDisk(url, slot: .ide(0))
                    }
                }
                isCreating = false
                dismiss()
            } catch {
                isCreating = false
                model.show(error)
            }
        }
    }
}
