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
    private var hasIDE: Bool { !catalog.ideTypeKeys.isEmpty }

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("At launch", scope: .shared) {
                Toggle("Insert floppy disks again at launch", isOn: $preferences.remountFloppies)
                    .settingsHelp(Text("Each mode remembers its own floppy disks."))
            }
            Group {
                Section("Internal drives", scope: .machine(editor.kind)) {
                    ForEach(catalog.hardDiskSlots, id: \.self) { slot in
                        if case .ide(let unit) = slot {
                            diskRow(slot, ideUnit: hasIDE ? unit : nil)
                        }
                    }
                    if hasIDE {
                        HStack {
                            Button("IDE Options…") { showIDEOptions = true }
                            if !editor.settings.ideEnabled {
                                Label("SW2-6", systemImage: "exclamationmark.triangle.fill")
                                    .foregroundStyle(.secondary)
                                    .settingsHelp(Text("To enable IDE, uncheck SW2-6 under Advanced > DIP switches, then reset the machine."))
                            }
                        }
                    } else {
                        LockedSetting("IDE / CD-ROM", mode: .pc9821,
                                      help: Text("Only PC-9821 mode has IDE units. PC-9801 mode has the two SASI hard disks above."))
                    }
                }
                Section("SCSI", scope: .machine(editor.kind)) {
                    if catalog.has("USENP2ST") {
                        Toggle("Fast SCSI (npstor)", isOn: editor.bool("USENP2ST"))
                            .settingsHelp(Text("Use the NP21/W npstor driver in Windows 2000 with a SCSI disk below (512-byte sectors, up to 15 heads). Reset to apply. IDE drives are unaffected."))
                    }
                    ForEach(catalog.hardDiskSlots, id: \.self) { slot in
                        if case .scsi = slot { diskRow(slot) }
                    }
                }
                Section("Floppy Disks", scope: .machine(editor.kind)) {
                    if catalog.availability(of: MachineIcon.floppy144Key) == .live {
                        Toggle("1.44 MB floppy support (3.5-inch drives)", isOn: editor.bool(MachineIcon.floppy144Key))
                            .settingsHelp(Text("The drives also read 1.44 MB disks, as the 3.5-inch drives of later PC-9801 models do. Takes effect when the machine is reset."))
                    } else {
                        LabeledContent("1.44 MB floppy support (3.5-inch drives)") {
                            Image(systemName: "checkmark")
                                .accessibilityLabel("Always on")
                        }
                        .settingsHelp(Text("PC-9821 mode always has 1.44 MB floppy support."))
                    }
                    Button("New Disk Image…") { model.showNewDisk(.floppy) }
                }
            }
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .drives, model: model, editor: editor,
                               resetMessage: "Changes take effect when the machine is reset.")
        }
        .modifier(SettingsPaneHeight())
        .sheet(isPresented: $showIDEOptions) {
            IDEOptionsSheet(editor: editor)
        }
    }

    /// Both cores call their internal slots .ide. Only the PC-9821 has
    /// a device picker. The slot and its image stay on the same line.
    @ViewBuilder
    private func diskRow(_ slot: DiskSlot, ideUnit: Int? = nil) -> some View {
        let type = ideUnit.map { editor.settings.ideTypes[$0] } ?? IDEDeviceType.hardDisk
        let name = DriveNames.slot(slot, machine: editor.kind)
        let waitingForCD = type == .hardDisk && ideUnit.map {
            catalog.isCDUnit($0, cdDrive: model.session.cdDrive, settingsAtReset: model.resetTracker.baseline)
        } == true
        let savedImage = model.machineType == editor.kind ? model.hardDisks[slot] : nil
        HStack(spacing: 8) {
            Label {
                Text(name).monospacedDigit()
            } icon: {
                Image(systemName: type == .cdrom ? "opticaldisc" : "internaldrive")
                    .foregroundStyle(type == .none ? .tertiary : .secondary)
            }
            .frame(width: 96, alignment: .leading)
            .settingsHelp(slotHelp(slot))
            if let ideUnit {
                Picker(name, selection: $editor.settings.ideTypes[ideUnit]) {
                    Text("None").tag(IDEDeviceType.none)
                    Text("Hard Disk").tag(IDEDeviceType.hardDisk)
                    Text("CD-ROM").tag(IDEDeviceType.cdrom)
                }
                .labelsHidden()
                .frame(width: 132, alignment: .trailing)
                .settingsHelp(slotHelp(slot))
            }
            if waitingForCD {
                afterReset(Text("This unit is still a CD-ROM drive. Reset before choosing or removing a hard disk image."))
            } else if type == .hardDisk {
                imageControls(slot)
            } else if type == .cdrom, let ideUnit {
                cdRow(ideUnit)
            } else if let savedImage {
                retainedImage(savedImage)
            } else {
                Spacer()
            }
        }
        if type == .hardDisk && !waitingForCD {
            problemRow(slot).padding(.leading, 104)
        } else if type != .none, let savedImage {
            retainedImage(savedImage).padding(.leading, 104)
        }
        // Keep access to the running drive directly under its pending
        // assignment, without listing the same unit a second time.
        if let ideUnit, type != .cdrom, model.session.cdDrive == ideUnit {
            HStack(spacing: 8) {
                Label("CD-ROM", systemImage: "opticaldisc")
                    .foregroundStyle(.secondary)
                    .frame(width: 132, alignment: .leading)
                discControls
            }
            .padding(.leading, 104)
            .settingsHelp(Text("This drive remains connected until the machine is reset."))
        }
    }

    /// Changing the unit type leaves HDDnFILE intact. Keep the image
    /// visible without suggesting that it is a disc or can be edited now.
    private func retainedImage(_ path: String) -> some View {
        let name = URL(fileURLWithPath: path).lastPathComponent
        return Label(name, systemImage: "pause.circle")
            .font(.callout)
            .foregroundStyle(.secondary)
            .lineLimit(1)
            .truncationMode(.middle)
            .frame(maxWidth: .infinity, alignment: .leading)
            .accessibilityLabel("Saved hard disk image: \(name)")
            .settingsHelp(Text("The hard disk image is kept. You can change or remove it when the unit is a hard disk.\n\(path)"))
    }

    private func afterReset(_ help: Text) -> some View {
        Label("After reset", systemImage: "arrow.counterclockwise")
            .foregroundStyle(.secondary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .settingsHelp(help)
    }

    private func slotHelp(_ slot: DiskSlot) -> Text {
        switch slot {
        case .ide where !hasIDE:
            Text("PC-9801 uses two SASI hard disks. Its disk images are separate from the PC-9821 IDE images.")
        case .ide:
            Text(DiskSlotName.name(slot, machine: editor.kind))
        case .scsi:
            Text("Both modes have SCSI drives. Each mode remembers its own disk images.")
        }
    }

    /// Only the first CD-ROM unit can take a disc (np2a_cd_drive).
    /// A pending change must never operate on a different unit.
    @ViewBuilder
    private func cdRow(_ unit: Int) -> some View {
        let configured = editor.settings.ideTypes.firstIndex(of: .cdrom)
        let active = model.session.isRunning ? model.session.cdDrive : configured
        if unit == active {
            discControls
        } else if unit == configured {
            afterReset(Text("Reset to use the new drive assignment. IDE also requires SW2-6 to be unchecked."))
        } else {
            Image(systemName: "lock.fill")
                .foregroundStyle(.secondary)
                .help("Only the first IDE unit set to CD-ROM can take a disc.")
                .accessibilityLabel("Only the first IDE unit set to CD-ROM can take a disc.")
            Spacer()
        }
    }

    @ViewBuilder
    private var discControls: some View {
        let path = model.session.cdPath
        Text(path.map { URL(fileURLWithPath: $0).lastPathComponent } ?? String(localized: "No disc"))
            .lineLimit(1)
            .truncationMode(.middle)
            .foregroundStyle(path == nil ? .secondary : .primary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .help(path ?? "")
        Button("Insert…") { model.chooseCD(from: SettingsWindowLayout.shared.window) }
            .disabled(model.session.cdDrive == nil)
        Button {
            model.insertCD(nil)
        } label: {
            Image(systemName: "eject")
        }
        .buttonStyle(.borderless)
        .disabled(path == nil)
        .help("Eject")
        .accessibilityLabel("Eject")
    }

    @ViewBuilder
    private func imageControls(_ slot: DiskSlot) -> some View {
        // The editor moves to the next mode before the old machine stops.
        // A slot number may still refer to the previous machine's image.
        let path = model.machineType == editor.kind ? model.hardDisks[slot] ?? "" : ""
        let problem = model.machineType == editor.kind ? model.hardDiskProblems[slot] : nil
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
        .help("Remove image")
        .accessibilityLabel("Remove image")
    }

    /// Under a slot whose image NP2A cannot open: why, and what to do (the
    /// slot's Choose… button then starts at the file's folder, and choosing
    /// the file gives NP2A access to it).
    @ViewBuilder
    private func problemRow(_ slot: DiskSlot) -> some View {
        if model.machineType == editor.kind, let problem = model.hardDiskProblems[slot], model.hardDisks[slot] != nil {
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

    static let keys = ["AIDEBIOS", "IDERWAIT", "IDEWWAIT", "USECDECC"]

    var body: some View {
        SettingsSheet(title: "IDE Options", restoreTitle: "Restore IDE Defaults",
                      keys: Self.keys, editor: editor) {
            Section {
                Toggle("Check disk geometry before using an external IDE BIOS", isOn: editor.bool("AIDEBIOS"))
                    .settingsHelp(Text("Enable both the system and IDE BIOS images in General. With this check on, disks other than 8 heads and 17 sectors use the built-in IDE BIOS."))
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
