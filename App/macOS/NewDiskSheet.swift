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
    @State private var hardDiskFormat: NewHardDiskFormat
    /// The size field's text; New Disk Image takes it only when it is a
    /// size the format allows (NewHardDiskFormat.size(from:)).
    @State private var sizeText = "40"
    @State private var label = ""
    @State private var insertAfterCreating = true
    @State private var emptyBootSector: Bool
    @State private var isCreating = false
    @State private var creationError: String?
    /// The sheet's window: the save panel is a sheet on it.
    @State private var window: NSWindow?

    init(model: AppModel, sizeText: String = "40", hardDiskFormat: NewHardDiskFormat = .nhd,
         emptyBootSector: Bool = false) {
        _sizeText = State(initialValue: sizeText)
        _hardDiskFormat = State(initialValue: hardDiskFormat)
        _emptyBootSector = State(initialValue: emptyBootSector)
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
                        Text("HDD (Virtual98, SCSI)").tag(NewHardDiskFormat.vhd)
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
                    if hardDiskFormat.supportsEmptyBootSector {
                        Toggle("Leave the boot sector empty", isOn: $emptyBootSector)
                            .settingsHelp(Text("Select this to let Windows 2000 Setup initialize the disk and install its own boot code."))
                    }
                    if let slot = model.availableDiskSlots.first(where: { $0.acceptsHardDisk(fileExtension: hardDiskFormat.fileExtension) }) {
                        Toggle(isOn: $insertAfterCreating) {
                            Text("Attach as \(DriveNames.slot(slot, machine: model.machineType))")
                            Text("Takes effect when the machine is reset.")
                        }
                    } else {
                        Text("No Available Drive").foregroundStyle(.secondary)
                    }
                }
            }
            .formStyle(.grouped)
            .disabled(isCreating)
            HStack {
                if isCreating {
                    ProgressView().controlSize(.small)
                    Text("Creating Disk Image…").foregroundStyle(.secondary)
                }
                Spacer()
                Button("Cancel", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                    .disabled(isCreating)
                Button("Create…") { create() }
                    .keyboardShortcut(.defaultAction)
                    .disabled(isCreating || (kind == .hardDisk && size == nil))
            }
        }
        .padding()
        .frame(width: 440)
        .interactiveDismissDisabled(isCreating)
        .alert("Could Not Create the Disk Image",
               isPresented: Binding(get: { creationError != nil }, set: { if !$0 { creationError = nil } })) {
            Button("OK") { creationError = nil }
        } message: {
            Text(creationError ?? "")
        }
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
        let machine = model.machineType
        let isFloppy = kind == .floppy
        let floppyFormat = floppyFormat
        let hardDiskFormat = hardDiskFormat
        let leaveEmpty = hardDiskFormat.supportsEmptyBootSector && emptyBootSector
        guard isFloppy || size != nil else {
            isCreating = false
            return
        }
        let sizeMB = size ?? 0
        let label = label
        let insert = insertAfterCreating && (isFloppy || model.availableDiskSlots.contains {
            $0.acceptsHardDisk(fileExtension: hardDiskFormat.fileExtension)
        })
        Task {
            defer { isCreating = false }
            do {
                if try await model.bookmarks.wouldReplaceMountedImage(url, in: model.session) {
                    creationError = String(localized: "“\(url.lastPathComponent)” is in use. Choose a different name, or eject the image before replacing it.")
                    return
                }
                try await Task.detached {
                    if isFloppy {
                        try EmulatorCore.createFloppy(at: url, format: floppyFormat, label: label)
                    } else {
                        try EmulatorCore.createHardDisk(at: url, format: hardDiskFormat, sizeMB: sizeMB,
                                                        emptyBootSector: leaveEmpty)
                    }
                }.value
                if insert && model.machineType == machine && !model.isSwitchingMachineType {
                    model.open([url])
                }
                dismiss()
            } catch {
                creationError = AppModel.describe(error)
            }
        }
    }
}
