// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import NP2Kit
import SwiftUI

/// This is a host choice. Never mark the guest hardware as needing a reset.
struct RSExecutionSection: View {
    let model: AppModel
    @State private var switching = false

    var body: some View {
        Section("RS execution", scope: .machine(.pc9821)) {
            Picker("Run on this Mac", selection: selection) {
                Text("Automatic (Arm64 JIT)").tag(RSBackend.automatic)
                Text("CPU boost (experimental)").tag(RSBackend.turbo)
                Text("Interpreter").tag(RSBackend.portable)
                Text("Hypervisor with TSO").tag(RSBackend.tso)
                Text("Hypervisor without TSO").tag(RSBackend.hvf)
            }
            .disabled(switching)
            .settingsHelp(model.preferences.rsBackend == .turbo
                ? Text("Runs eligible computations faster when the Mac has time to spare. The display, timers and audio keep their original rates. Use Automatic for timing-sensitive software.")
                : Text("Switch instantly without resetting. Automatic translates hot code directly. Hypervisor tries eligible loops in an Arm VM. If unavailable, RS falls back to the JIT or interpreter."))
            if let status = model.rsDisplayStatus {
                LabeledContent("Active execution") {
                    HStack(spacing: 6) {
                        if !honored(status) {
                            Image(systemName: "exclamationmark.triangle")
                                .foregroundStyle(.orange)
                                .accessibilityLabel("Using a fallback")
                        }
                        Text(active(status))
                            .foregroundStyle(.secondary)
                    }
                }
                .settingsHelp(Text("TSO applies only inside the Arm VM. Device access and timing stay with the PC-98 emulator."))
                if status.requested == .turbo {
                    LabeledContent("Boost target") {
                        if status.boost > 0 {
                            Text(verbatim: "×\(status.boost)").monospacedDigit()
                        } else {
                            Text("Requires RS (IA-32) and JIT").foregroundStyle(.secondary)
                        }
                    }
                    .settingsHelp(Text("The target applies to translated computations in registers and RAM. It changes with the load. It is neither a measured speed nor the PC-98 clock."))
                }
            }
        }
    }

    private var selection: Binding<RSBackend> {
        Binding(get: { model.preferences.rsBackend }, set: { mode in
            guard !switching, model.session.kind == .pc9821 else { return }
            switching = true
            Task {
                defer { switching = false }
                do {
                    try await model.session.selectRSBackend(mode)
                    model.preferences.rsBackend = mode
                } catch {
                    if model.session.isRunning && model.session.kind == .pc9821 { model.show(error) }
                }
            }
        })
    }

    private func honored(_ s: RSStatus) -> Bool {
        switch s.requested {
        case .automatic, .portable: true
        case .turbo: s.jit && s.boost > 0
        case .hvf: s.vm
        case .tso: s.tso
        }
    }

    private func active(_ s: RSStatus) -> String {
        if s.tso { return "Arm64 JIT + HVF (TSO)" }
        if s.vm { return "Arm64 JIT + HVF" }
        return s.jit ? "Arm64 JIT" : String(localized: "Interpreter")
    }
}

/// Number of processors fitted at reset and how many the guest actually started.
struct RSProcessorsRow: View {
    let model: AppModel
    let editor: MachineSettingsEditor
    let supportsMP: Bool

    var body: some View {
        let count = editor.number("rs_cpus")
        LabeledContent("PC-9821 CPUs") {
            Picker("PC-9821 CPUs", selection: count) {
                ForEach([1, 2, 4, 8], id: \.self) { value in
                    Text(verbatim: String(value)).tag(value)
                        .selectionDisabled(!supportsMP && value != 1)
                }
            }
            .labelsHidden()
            .pickerStyle(.segmented)
            .frame(width: 170)
            .disabled(!supportsMP && count.wrappedValue == 1)
        }
        .settingsHelp(supportsMP
            ? Text("Use 1 for classic software. More CPUs require the emulated BIOS and an SMP guest. For dual-CPU Windows 2000, select 2 before installing. Reset to apply.")
            : Text("For multiple CPUs choose RS (IA-32), a PC-9801VX or VM compatibility model and the emulated BIOS. Other profiles run with one CPU."))
        if supportsMP && count.wrappedValue == 1 {
            Toggle("Keep APIC enabled with one CPU", isOn: editor.bool("rs_apic"))
                .settingsHelp(Text("Use this for a guest that requires an MPS interrupt controller. With two or more CPUs, APIC is always enabled. Reset to apply."))
        }
        if let status = model.rsDisplayStatus, status.hasAPIC || count.wrappedValue > 1 {
            LabeledContent("Started CPUs") {
                HStack(spacing: 5) {
                    if status.hasAPIC && status.processors == 1 {
                        Text(verbatim: "APIC")
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    ForEach(0..<status.processors, id: \.self) { i in
                        let started = status.onlineMask & (1 << i) != 0
                        Image(systemName: started ? "cpu.fill" : "cpu")
                            .foregroundStyle(started ? AnyShapeStyle(Color.accentColor) : AnyShapeStyle(.secondary))
                            .accessibilityHidden(true)
                    }
                    Text(verbatim: "\(status.onlineProcessors) / \(status.processors)")
                        .monospacedDigit()
                        .padding(.leading, 3)
                }
            }
            .settingsHelp(Text("Filled icons show CPUs started by the guest, including halted ones. The total is the running configuration. A saved state restores its own CPU count."))
            if count.wrappedValue > 1 && status.processors == 1 && !SettingsPane.machine.resetKeys.contains(where: model.pendingResetChanges.contains) {
                Label("Multiple CPUs require RS (IA-32) and the emulated PC-98 BIOS.", systemImage: "info.circle")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }
}
