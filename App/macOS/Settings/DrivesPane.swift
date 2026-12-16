//
// DrivesPane.swift: the Drives pane of the Settings window and its IDE
// Options sheet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// The IDE units, SCSI images and the CD-ROM drive (NP2kai for Windows: the
/// IDE dialog, the HardDisk menus).
struct DrivesPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showIDEOptions = false

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section {
                ForEach(0..<4, id: \.self) { unit in
                    Picker(DiskSlotName.name(.ide(unit)), selection: $editor.settings.ideTypes[unit]) {
                        Text("None").tag(IDEDeviceType.none)
                        Text("Hard Disk").tag(IDEDeviceType.hardDisk)
                        Text("CD-ROM").tag(IDEDeviceType.cdrom)
                    }
                    if editor.settings.ideTypes[unit] == .hardDisk {
                        HStack {
                            imageControls(.ide(unit))
                        }
                        .padding(.leading, 16)
                        problemRow(.ide(unit))
                            .padding(.leading, 16)
                    }
                }
                Button("IDE Options…") { showIDEOptions = true }
            } header: {
                Text("IDE")
            } footer: {
                if let unit = MachineSettings.defaults.ideTypes.firstIndex(of: .cdrom) {
                    Text("By default \(DriveNames.slot(.ide(unit))) is the CD-ROM drive.")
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
                LabeledContent("Disc") {
                    Text(model.session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent } ?? String(localized: "None"))
                        .lineLimit(1)
                        .truncationMode(.middle)
                }
                HStack {
                    Button("Insert…") { model.chooseCD() }
                    Button("Eject") { model.insertCD(nil) }
                        .disabled(model.session.cdPath == nil)
                }
                .disabled(model.session.cdDrive == nil)
            }
            Section {
                Button("New Disk Image…") { model.showNewDisk(.floppy) }
                Toggle("Insert floppy disks again at launch", isOn: $preferences.remountFloppies)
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
        .help(problem.map { "\($0.title): \(path)\n\($0.help)" } ?? path)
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

    /// Under a slot whose image NP2A cannot open: why, and the way to
    /// choose the file (which also gives NP2A access to it).
    @ViewBuilder
    private func problemRow(_ slot: DiskSlot) -> some View {
        if let problem = model.hardDiskProblems[slot], let path = model.hardDisks[slot] {
            VStack(alignment: .leading, spacing: 6) {
                Label {
                    Text(problem.help)
                        .fixedSize(horizontal: false, vertical: true)
                } icon: {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .foregroundStyle(.yellow)
                }
                .font(.callout)
                .foregroundStyle(.secondary)
                Button("Choose “\(DriveNames.fileName(path))”…") {
                    model.chooseHardDisk(slot: slot, from: SettingsWindowLayout.shared.window, near: path)
                }
            }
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
        let info = EmulatorCore.settingInfo(key)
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
