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
    /// The size field's text; New Disk Image takes it only when it is a
    /// size the format allows (NewHardDiskFormat.size(from:)).
    @State private var sizeText = "40"
    @State private var label = ""
    @State private var insertAfterCreating = true
    @State private var isCreating = false
    /// The sheet's window: the save panel is a sheet on it.
    @State private var window: NSWindow?

    init(model: AppModel, sizeText: String = "40") {
        _sizeText = State(initialValue: sizeText)
        self.model = model
        _kind = State(initialValue: model.newDiskKind)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("New Disk Image")
                .font(.headline)
                .background(WindowAccessor(window: $window))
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
                    LabeledContent("Disk label") {
                        TextField("Disk label", text: $label, prompt: Text("Optional"))
                            .labelsHidden()
                            .textFieldStyle(.roundedBorder)
                            .frame(width: 200)
                    }
                    .unavailableRow(floppyFormat == .raw2HD || floppyFormat == .raw144,
                                    help: Text("Raw images have no disk label."))
                    Toggle("Insert into the first empty drive", isOn: $insertAfterCreating)
                } else {
                    Picker("Format", selection: $hardDiskFormat) {
                        Text("NHD (T98-Next)").tag(NewHardDiskFormat.nhd)
                        Text("HDI (Anex86)").tag(NewHardDiskFormat.hdi)
                        Text("THD (T98)").tag(NewHardDiskFormat.thd)
                        Text("VHD (T98-Next)").tag(NewHardDiskFormat.vhd)
                    }
                    let range = sizeRange
                    LabeledContent("Size") {
                        HStack(spacing: 6) {
                            TextField("Size", text: $sizeText)
                                .labelsHidden()
                                .textFieldStyle(.roundedBorder)
                                .multilineTextAlignment(.trailing)
                                .frame(width: 90)
                            Text(verbatim: "MB")
                                .foregroundStyle(.secondary)
                            Stepper("Size", value: stepperValue, in: range,
                                    step: stepperValue.wrappedValue >= 100 ? 10 : 1)
                                .labelsHidden()
                        }
                    }
                    if size == nil {
                        Label("Enter a size from \(range.lowerBound) to \(range.upperBound) MB.",
                              systemImage: "exclamationmark.circle")
                            .font(.callout)
                            .foregroundStyle(.red)
                    } else {
                        Text("Sizes from \(range.lowerBound) to \(range.upperBound) MB.")
                            .font(.callout)
                            .foregroundStyle(.secondary)
                    }
                    Toggle(isOn: $insertAfterCreating) {
                        Text("Attach as IDE #0")
                        Text("Takes effect when the machine is reset.")
                    }
                }
            }
            .formStyle(.grouped)
            HStack {
                Spacer()
                Button("Cancel", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button("Create…") { create() }
                    .keyboardShortcut(.defaultAction)
                    .disabled(isCreating || (kind == .hardDisk && size == nil))
            }
        }
        .padding()
        .frame(width: 440)
        .onChange(of: hardDiskFormat) { _, _ in
            // A size the new format does not allow moves into its range.
            if size == nil {
                sizeText = String(stepperValue.wrappedValue)
            }
        }
    }

    private var sizeRange: ClosedRange<Int> {
        hardDiskFormat.sizeRange(allowingLargeImages: model.preferences.largeHardDisks)
    }

    /// The typed size, if the format allows it.
    private var size: Int? {
        hardDiskFormat.size(from: sizeText, allowingLargeImages: model.preferences.largeHardDisks)
    }

    /// The stepper steps from the typed size, or from the nearest size
    /// allowed when the text is not one.
    private var stepperValue: Binding<Int> {
        Binding(get: {
            let range = sizeRange
            if let size { return size }
            let typed = Int((sizeText.applyingTransform(.fullwidthToHalfwidth, reverse: false) ?? sizeText)
                .filter { $0.isASCII && $0.isNumber }) ?? range.lowerBound
            return min(max(typed, range.lowerBound), range.upperBound)
        }, set: { sizeText = String($0) })
    }

    private func create() {
        let panel = NSSavePanel()
        let ext = kind == .floppy ? floppyFormat.fileExtension : hardDiskFormat.fileExtension
        panel.nameFieldStringValue = String(localized: "New Disk") + "." + ext
        if let type = UTType(filenameExtension: ext, conformingTo: .data) {
            panel.allowedContentTypes = [type]
        }
        model.present(panel, on: window) { urls in
            if let url = urls.first { create(at: url) }
        }
    }

    private func create(at url: URL) {
        isCreating = true
        let isFloppy = kind == .floppy
        let floppyFormat = floppyFormat
        let hardDiskFormat = hardDiskFormat
        guard isFloppy || size != nil else {
            isCreating = false
            return
        }
        let sizeMB = size ?? 0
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
