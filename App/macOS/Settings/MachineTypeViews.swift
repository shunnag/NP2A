//
// MachineTypeViews.swift: the machine type choice and the notes of the
// settings one machine type lacks.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// A line under settings the machine type NP2A runs does not have or does
/// not use (CoreCatalog.Availability): the rows stay, disabled, and this
/// says which machine type has them.
struct MachineTypeNote: View {
    let text: LocalizedStringKey
    var symbol = "info.circle"

    init(_ text: LocalizedStringKey, symbol: String = "info.circle") {
        self.text = text
        self.symbol = symbol
    }

    var body: some View {
        Label {
            Text(text)
                .fixedSize(horizontal: false, vertical: true)
        } icon: {
            Image(systemName: symbol)
        }
        .font(.callout)
        .foregroundStyle(.secondary)
    }
}

/// Settings > Machine > Machine mode: PC-9821 or PC-9801 (AppModel.chooseMachineType,
/// which asks first while a machine runs, in a sheet on the Settings
/// window). Takes a choice whatever the machine does, after a failed start
/// too (MachineTypeSwitch.controlsEnabled). The control shows the mode NP2A
/// runs: the one chosen while the question is up, and again the one that
/// runs once it is answered (Cancel, or a switch that did not happen).
struct MachineTypeSection: View {
    let model: AppModel
    /// The mode chosen while its question is up (nil: none).
    @State private var chosen: CoreKind?

    var body: some View {
        Section {
            LabeledContent("Machine mode") {
                Picker("Machine mode", selection: selection) {
                    Text(verbatim: CoreKind.pc9821.displayName).tag(CoreKind.pc9821)
                    Text(verbatim: CoreKind.pc9801.displayName).tag(CoreKind.pc9801)
                }
                .labelsHidden()
                .pickerStyle(.segmented)
                .fixedSize()
                .disabled(!model.machineTypeControlsEnabled)
            }
            Text(model.machineType == .pc9821
                 ? "A PC-9821 with a 32-bit CPU (IA-32), IDE hard disks, a CD-ROM drive and a PCI bus."
                 : "A PC-9801 with an 80286 or V30 CPU, SASI hard disks and 1.44 MB floppy support to choose.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        } footer: {
            Text("Each mode keeps its own settings, disks and saved states. Switching stops the running machine and starts the other mode.")
                .font(.callout)
                .foregroundStyle(.secondary)
        }
    }

    /// The control's value: the mode chosen while its question is up, else
    /// the mode NP2A runs. A choice the question does not carry out goes
    /// back to that one, which the control then shows again (a value that
    /// does not change would leave the control on the segment clicked).
    private var selection: Binding<CoreKind> {
        Binding(get: { chosen ?? model.machineType }, set: { kind in
            guard kind != (chosen ?? model.machineType) || !model.session.isRunning else { return }
            chosen = kind
            Task {
                await model.chooseMachineType(kind, from: SettingsWindowLayout.shared.window)
                chosen = nil
            }
        })
    }
}
