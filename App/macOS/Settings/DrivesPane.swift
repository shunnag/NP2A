//
// DrivesPane.swift: the Drives pane of the Settings window and its IDE
// Options sheet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// The IDE units (the SASI units in PC-9801 mode), SCSI images, the CD-ROM
/// drive and 1.44 MB floppy support (NP2kai for Windows: the IDE dialog,
/// the HardDisk menus; NP2kai's PC-9801 build: the SASI menus and the
/// Configure dialog's 1.44MB FDD support).
struct DrivesPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showIDEOptions = false

    /// The machine type whose settings the pane shows.
    private var catalog: CoreCatalog { editor.catalog }
    private var hasIDE: Bool { catalog.availability(of: "IDE1TYPE") == .live }

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            if catalog.kind == .pc9801 {
                // The PC-9801 machine's two hard disks (HDD1FILE and
                // HDD2FILE), on the SASI interface: no IDE controller.
                Section {
                    ForEach(0..<2, id: \.self) { unit in
                        HStack {
                            Text(DriveNames.slot(.ide(unit), machine: .pc9801))
                                .frame(width: 80, alignment: .leading)
                            imageControls(.ide(unit))
                        }
                        problemRow(.ide(unit))
                            .padding(.leading, 88)
                    }
                } header: {
                    Text("SASI")
                }
            }
            Section {
                ForEach(0..<4, id: \.self) { unit in
                    Picker(DiskSlotName.name(.ide(unit)), selection: $editor.settings.ideTypes[unit]) {
                        Text("None").tag(IDEDeviceType.none)
                        Text("Hard Disk").tag(IDEDeviceType.hardDisk)
                        Text("CD-ROM").tag(IDEDeviceType.cdrom)
                    }
                    .unavailableRow(!hasIDE)
                    if hasIDE, editor.settings.ideTypes[unit] == .hardDisk {
                        HStack {
                            imageControls(.ide(unit))
                        }
                        .padding(.leading, 16)
                        problemRow(.ide(unit))
                            .padding(.leading, 16)
                    }
                }
                Button("IDE Options…") { showIDEOptions = true }
                    .unavailableRow(!hasIDE)
                if !hasIDE {
                    MachineTypeNote("Only PC-9821 mode has IDE units. PC-9801 mode has the two SASI hard disks above.")
                }
            } header: {
                Text("IDE")
            } footer: {
                if hasIDE, let unit = MachineSettings(kind: .pc9821).ideTypes.firstIndex(of: .cdrom) {
                    Text("By default \(DriveNames.slot(.ide(unit), machine: .pc9821)) is the CD-ROM drive.")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
            }
            Section("SCSI") {
                ForEach(0..<4, id: \.self) { unit in
                    HStack {
                        Text(DiskSlotName.name(.scsi(unit)))
                            .frame(width: 80, alignment: .leading)
                        imageControls(.scsi(unit))
                    }
                    problemRow(.scsi(unit))
                        .padding(.leading, 88)
                }
            }
            Section("CD-ROM") {
                LabeledContent("Drive") {
                    Text(model.session.cdDrive.map { DiskSlotName.name(.ide($0)) } ?? String(localized: "None"))
                }
                .unavailableRow(!catalog.hasCDDrive)
                LabeledContent("Disc") {
                    Text(model.session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent } ?? String(localized: "None"))
                        .lineLimit(1)
                        .truncationMode(.middle)
                }
                .unavailableRow(!catalog.hasCDDrive)
                HStack {
                    Button("Insert…") { model.chooseCD() }
                    Button("Eject") { model.insertCD(nil) }
                        .disabled(model.session.cdPath == nil)
                }
                .disabled(model.session.cdDrive == nil)
                if !catalog.hasCDDrive {
                    MachineTypeNote("Only PC-9821 mode has a CD-ROM drive.")
                }
            }
            Section {
                // USE144FD: read at reset by the PC-9801 core only; the
                // PC-9821 always has it (io/fdc.c).
                if catalog.availability(of: MachineIcon.floppy144Key) == .live {
                    Toggle("1.44 MB floppy support (3.5-inch drives)", isOn: editor.bool(MachineIcon.floppy144Key))
                    MachineTypeNote("The drives also read 1.44 MB disks, as the 3.5-inch drives of later PC-9801 models do. Takes effect when the machine is reset.",
                                    symbol: "info.circle")
                } else {
                    Toggle("1.44 MB floppy support (3.5-inch drives)", isOn: .constant(true))
                        .unavailableRow(true)
                    MachineTypeNote("PC-9821 mode always has 1.44 MB floppy support.")
                }
                Button("New Disk Image…") { model.showNewDisk(.floppy) }
                Toggle("Insert floppy disks again at launch", isOn: $preferences.remountFloppies)
            } header: {
                Text("Floppy Disks")
            }
        }
        .formStyle(.grouped)
        .disabled(!editor.isLoaded)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .drives, model: model, editor: editor,
                               resetMessage: "Changes take effect when the machine is reset.")
        }
        .modifier(SettingsPaneHeight())
        .sheet(isPresented: $showIDEOptions) {
            IDEOptionsSheet(editor: editor)
        }
    }

    @ViewBuilder
    private func imageControls(_ slot: DiskSlot) -> some View {
        let path = model.hardDisks[slot] ?? ""
        let problem = model.hardDiskProblems[slot]
        HStack(spacing: 4) {
            if let problem {
                Image(systemName: "exclamationmark.triangle.fill")
                    .foregroundStyle(.yellow)
                    .accessibilityLabel(Text(problem.title))
            }
            Text(path.isEmpty ? String(localized: "No image") : URL(fileURLWithPath: path).lastPathComponent)
                .lineLimit(1)
                .truncationMode(.middle)
                .foregroundStyle(path.isEmpty ? .secondary : .primary)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        // The whole path (the row shows the file name, and the problem row
        // under it why NP2A cannot open it).
        .help(problem.map { "\($0.title)\n\(path)" } ?? path)
        Button("Choose…") {
            model.chooseHardDisk(slot: slot, from: SettingsWindowLayout.shared.window,
                                 near: problem == nil ? nil : path)
        }
        Button {
            model.attachHardDisk(nil, slot: slot)
        } label: {
            Image(systemName: "minus.circle")
        }
        .buttonStyle(.borderless)
        .disabled(path.isEmpty)
        .accessibilityLabel("Remove image")
    }

    /// Under a slot whose image NP2A cannot open: why, and what to do (the
    /// slot's Choose… button then starts at the file's folder, and choosing
    /// the file gives NP2A access to it).
    @ViewBuilder
    private func problemRow(_ slot: DiskSlot) -> some View {
        if let problem = model.hardDiskProblems[slot], model.hardDisks[slot] != nil {
            Label {
                Text(problem.help)
                    .fixedSize(horizontal: false, vertical: true)
            } icon: {
                Image(systemName: "exclamationmark.triangle.fill")
                    .foregroundStyle(.yellow)
            }
            .font(.callout)
            .foregroundStyle(.secondary)
        }
    }
}

/// The IDE BIOS, the interrupt delays and CD-ROM error correction (NP2kai
/// for Windows: the IDE dialog, windows/dialog/d_ide.cpp).
struct IDEOptionsSheet: View {
    @Bindable var editor: MachineSettingsEditor

    static let keys = ["IDE_BIOS", "AIDEBIOS", "IDERWAIT", "IDEWWAIT", "USECDECC"]

    var body: some View {
        SettingsSheet(title: "IDE Options", restoreTitle: "Restore IDE Defaults",
                      keys: Self.keys, editor: editor) {
            Section {
                Toggle("Use the IDE BIOS", isOn: editor.bool("IDE_BIOS"))
                Toggle("Choose the IDE BIOS automatically", isOn: editor.bool("AIDEBIOS"))
                delay("Interrupt delay after reading", "IDERWAIT")
                delay("Interrupt delay after writing", "IDEWWAIT")
            } footer: {
                Text("The delays are in CPU clocks. Changes take effect when the machine is reset.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section {
                Toggle("Emulate CD-ROM error correction (EDC/ECC)", isOn: editor.bool("USECDECC"))
            }
        }
    }

    /// A delay in CPU clocks, in a bordered field with its unit.
    private func delay(_ title: LocalizedStringKey, _ key: String) -> some View {
        let info = EmulatorCore.settingInfo(key, kind: .pc9821)
            ?? EmulatorCore.settingInfo(key, kind: editor.kind)
        let low = Int(clamping: info?.minimum ?? 0)
        let high = Int(clamping: info?.maximum ?? UInt64(Int32.max))
        let value = editor.number(key)
        let clamped = Binding(get: { value.wrappedValue }, set: { value.wrappedValue = min(max($0, low), high) })
        return LabeledContent(title) {
            HStack(spacing: 6) {
                TextField(title, value: clamped, format: .number.grouping(.never))
                    .labelsHidden()
                    .textFieldStyle(.roundedBorder)
                    .multilineTextAlignment(.trailing)
                    .frame(width: 100)
                Text("clocks")
                    .foregroundStyle(.secondary)
            }
        }
    }
}
