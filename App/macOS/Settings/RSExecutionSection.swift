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
                Text("Interpreter").tag(RSBackend.portable)
                Text("Hypervisor with TSO").tag(RSBackend.tso)
                Text("Hypervisor without TSO").tag(RSBackend.hvf)
            }
            .disabled(switching)
            .settingsHelp(Text("Switch instantly without resetting. Automatic translates hot code directly. Hypervisor tries eligible loops in an Arm VM. If unavailable, RS falls back to the JIT or interpreter."))
            if let status = model.session.rsStatus {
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
