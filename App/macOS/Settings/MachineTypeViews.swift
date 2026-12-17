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

/// Settings > Machine > Machine type: PC-9821 or PC-9801
/// (AppModel.chooseMachineType, which asks first while a machine runs).
/// Takes a choice whatever the machine does, after a failed start too
/// (MachineTypeSwitch.controlsEnabled).
struct MachineTypeSection: View {
    let model: AppModel

    var body: some View {
        Section {
            Picker("Machine type", selection: Binding(get: { model.machineType },
                                                      set: { model.chooseMachineType($0) })) {
                Text(verbatim: CoreKind.pc9821.displayName).tag(CoreKind.pc9821)
                Text(verbatim: CoreKind.pc9801.displayName).tag(CoreKind.pc9801)
            }
            .pickerStyle(.segmented)
            .fixedSize()
            .disabled(!model.machineTypeControlsEnabled)
            Text(model.machineType == .pc9821
                 ? "A PC-9821 with a 32-bit CPU (IA-32), IDE hard disks, a CD-ROM drive and a PCI bus."
                 : "A PC-9801 with an 80286 or V30 CPU, SASI hard disks and 1.44 MB floppy support to choose.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        } footer: {
            Text("Each machine type keeps its own settings, disks and saved states. Switching stops the running machine and starts the other one.")
                .font(.callout)
                .foregroundStyle(.secondary)
        }
    }
}
