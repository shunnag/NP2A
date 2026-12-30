// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import NP2Kit
import SwiftUI

/// Each set handles the same PCI identifier. Selecting a guide here
/// changes only the instructions, never the emulated hardware.
struct RSVoodooGuide: View {
    private enum Guide { case dx7, dx8, rs3d }
    @State private var isPresented = false
    @State private var guide: Guide = .dx7

    private func disk(_ name: String) -> some View {
        Label {
            Text(verbatim: name).font(.system(.callout, design: .monospaced))
        } icon: {
            Image(systemName: "externaldrive")
        }
    }

    var body: some View {
        Button {
            isPresented.toggle()
        } label: {
            Label("Voodoo2 drivers for Windows 2000", systemImage: "info.circle")
        }
        .buttonStyle(.link)
        .accessibilityIdentifier("rs.voodoo2.guide")
        .popover(isPresented: $isPresented) {
            VStack(alignment: .leading, spacing: 12) {
                Picker("Setup instructions", selection: $guide) {
                    Text(verbatim: "Direct3D 7").tag(Guide.dx7)
                    Text(verbatim: "Direct3D 8").tag(Guide.dx8)
                    Text(verbatim: "RS3D").tag(Guide.rs3d)
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                Text("Start with a separate, PCI-ready copy of Windows for each driver. Leave the desktop on Xe10 during installation.")
                if guide == .rs3d {
                    disk("NP2A-RS-RS3D.hdm")
                    Text("Keep Xe10. Select RS3D.INF from the RS3D disk for each card in the hardware wizard.")
                } else {
                    if guide == .dx8 {
                        Text("Install DirectX 8.1b with PC-98 support first. Choose one of these two disks.")
                        VStack(alignment: .leading, spacing: 3) {
                            disk("NP2A-RS-D3D8-Setup.hdm")
                            Text("Direct3D handles vertices in Windows.").font(.callout)
                        }
                        VStack(alignment: .leading, spacing: 3) {
                            disk("NP2A-RS-D3D8-TL-Setup.hdm")
                            Text("RS handles vertex transforms and lighting (T&L).").font(.callout)
                        }
                    } else {
                        disk("NP2A-RS-D3D7-Setup.hdm")
                    }
                    Text("Cancel the hardware wizard. Run RSSETUP.EXE from the setup disk, shut down, switch the display to NPDISP, then run setup again.")
                }
                Divider()
                LabeledContent("Display after installation") {
                    Text(verbatim: guide == .rs3d ? "Xe10" : "NPDISP").bold()
                }
                Text("Metal runs supported draws automatically. The drivers are experimental and unsigned.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            .fixedSize(horizontal: false, vertical: true)
            .frame(width: 338, alignment: .leading)
            .textSelection(.enabled)
            .padding()
        }
    }
}

struct RSGPUDriverGuide: View {
    @State private var isPresented = false

    var body: some View {
        Button {
            isPresented.toggle()
        } label: {
            Label("RS-GPU drivers for Windows 2000", systemImage: "info.circle")
        }
        .buttonStyle(.link)
        .accessibilityIdentifier("rs.gpu.guide")
        .popover(isPresented: $isPresented) {
            VStack(alignment: .leading, spacing: 12) {
                Label {
                    Text(verbatim: "RS-GPU · Direct3D 8.1").bold()
                } icon: {
                    Image(systemName: "display")
                }
                Text("Use a copy of your Windows disk with DirectX 8.1b for PC-98 installed.")
                Label("Keep the current display. Insert the RS-GPU setup disk in drive 1 and run RSSETUP.EXE as administrator.", systemImage: "1.circle")
                Label("Eject the disk and shut down Windows. Set Voodoo2 to None and select RS-GPU under Display. Leave PCI unchanged.", systemImage: "2.circle")
                Label("Restart Windows and run RSSETUP.EXE again to verify the display.", systemImage: "3.circle")
                Divider()
                Text("RS-GPU uses the NPDISP driver interface. The NP21/W driver provides 2D display only.")
                Text("Metal runs supported draws automatically. The drivers are experimental and unsigned.")
                    .foregroundStyle(.secondary)
            }
            .font(.callout)
            .fixedSize(horizontal: false, vertical: true)
            .frame(width: 338, alignment: .leading)
            .textSelection(.enabled)
            .padding()
        }
    }
}

struct RSDriverLink: View {
    var body: some View {
        Link(destination: URL(string: "https://simk98.github.io/np21w/download.html")!) {
            Label("NP21/W drivers for Windows 2000", systemImage: "arrow.up.right.square")
        }
        .settingsHelp(Text("Install drivers inside Windows. Make NPDISP the primary display and disable the second monitor. Use the Windows 2000 mouse driver for seamless input."))
    }
}

/// This is a host choice. Never mark the guest hardware as needing a reset.
struct RSExecutionSection: View {
    let model: AppModel

    var body: some View {
        Section("RS execution", scope: .machine(.pc9821)) {
            Picker("Run on this Mac", selection: selection) {
                Text("Automatic (Arm64 JIT)").tag(RSBackend.automatic)
                Text("CPU boost (experimental)").tag(RSBackend.turbo)
                Text("Interpreter").tag(RSBackend.portable)
                Text("Hypervisor with TSO").tag(RSBackend.tso)
                Text("Hypervisor without TSO").tag(RSBackend.hvf)
            }
            .disabled(model.isSwitchingRSBackend)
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
                            Text("Requires RS-CPU (IA-32) and JIT").foregroundStyle(.secondary)
                        }
                    }
                    .settingsHelp(Text("The target applies to translated computations in registers and RAM. It changes with the load. It is neither a measured speed nor the PC-98 clock."))
                }
            }
        }
    }

    private var selection: Binding<RSBackend> {
        Binding(get: { model.preferences.rsBackend }, set: { mode in
            Task { await model.selectRSBackend(mode) }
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

/// Preview only. SettingsView commits a single edit and handles the normal
/// pending-reset indicator. A mode switch cannot write another machine.
struct RSWindows2000Sheet: View {
    let model: AppModel
    let editor: MachineSettingsEditor
    @Environment(\.dismiss) private var dismiss
    @State var selection = RSWindows2000.Selection()

    var body: some View {
        let profile = editor.isLoaded ? RSWindows2000(editor.settings) : nil
        let next = profile?.configuration(selection)
        let changeBackend = selection.restoreDefaults && model.preferences.rsBackend != AppPreferences.defaults.rsBackend
        let matches = next == editor.settings && !changeBackend
        VStack(alignment: .leading, spacing: 16) {
            Label("Windows 2000", systemImage: "cpu")
                .font(.title2.weight(.semibold))
            if let profile, let next {
                Text("Choose two CPUs before installing Windows. An existing installation needs the PC-9800 MPS multiprocessor HAL.")
                    .fixedSize(horizontal: false, vertical: true)
                Grid(alignment: .leading, horizontalSpacing: 20, verticalSpacing: 9) {
                    GridRow {
                        Text("CPU type").foregroundStyle(.secondary)
                        Text(verbatim: "2 × RS-CPU (IA-32)  ·  APIC  ·  SoftFloat")
                    }
                    GridRow {
                        Text("CPU clock").foregroundStyle(.secondary)
                        Text(verbatim: "2.4576 MHz × \(next.multiplier)  ·  \(next.cpuMHz.formatted(.number.precision(.fractionLength(2)))) MHz")
                    }
                    GridRow {
                        Text("Extended memory").foregroundStyle(.secondary)
                        Text(verbatim: "\(next.memoryMB) MB")
                    }
                    if selection.restoreDefaults {
                        GridRow {
                            Text("Run on this Mac").foregroundStyle(.secondary)
                            Text("Automatic (Arm64 JIT)")
                        }
                    }
                    GridRow {
                        Text("Compatibility model").foregroundStyle(.secondary)
                        Text("PC-9801VX · Built-in BIOS · 16-bit I/O")
                    }
                    GridRow {
                        Text(verbatim: "PCI").foregroundStyle(.secondary)
                        Label {
                            if next[bool: "USE98PCI"] { Text("On") } else { Text("Off") }
                        } icon: {
                            Image(systemName: "lock")
                        }
                        .help("Keep the PCI setting used during Windows installation.")
                    }
                }
                .monospacedDigit()
                Divider()
                Grid(alignment: .leading, horizontalSpacing: 14, verticalSpacing: 10) {
                    GridRow {
                        Text("Display")
                        Picker("Window accelerator", selection: $selection.display) {
                            Text("Keep current").tag(Optional<RSWindowAccelerator>.none)
                            Text(verbatim: "Cirrus · Xe10").tag(RSWindowAccelerator.cirrus)
                            Text(verbatim: next.rsUsesPCI3D ? "NPDISP" : "RS-GPU").tag(RSWindowAccelerator.npdisp)
                        }
                        .settingsHelp(Text("Xe10 uses the Windows Cirrus driver. RS-GPU and NPDISP require a separate driver. Install it before switching."))
                    }
                    GridRow {
                        Text("Sound")
                        Picker("Sound board", selection: $selection.audio) {
                            Text("Keep current").tag(RSWindows2000.Audio.keep)
                            Text(verbatim: "WSS · Mate-X").tag(RSWindows2000.Audio.mateX)
                            Text(verbatim: "PC-9801-86").tag(RSWindows2000.Audio.pc9801_86)
                            if editor.catalog.hasFeature(.soundBlaster16) {
                                Text(verbatim: "SB16").tag(RSWindows2000.Audio.soundBlaster16)
                                    .disabled(profile.midiUsesINT1)
                            }
                        }
                        .settingsHelp(profile.midiUsesINT1
                            ? Text("SB16 needs INT1 (IRQ 5), which a MIDI board is using. Check the MIDI interrupt in Devices and in Windows.")
                            : Text("WSS uses the Mate-X driver in Windows. The 86 and SB16 need separate NP21/W drivers. SB16 also needs files from Windows 2000. Choosing a board resets its switches."))
                    }
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                if profile.canPrepareIDE {
                    Toggle("Prepare primary IDE for a hard disk and CD-ROM", isOn: $selection.prepareIDE)
                        .settingsHelp(Text("Enables IDE and automatic IDE BIOS selection. Fills only unused slots. No image is mounted or created."))
                }
                if next.rsWindowAccelerator == .npdisp && !next.rsUsesPCI3D { RSGPUDriverGuide() }
                RSDriverLink()
                Text("Shut down Windows before resetting the PC-9821. Install any new drivers in Windows.")
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            HStack {
                Button("Restore Defaults") {
                    selection = .init(restoreDefaults: true)
                }
                .disabled(profile == nil || selection == .init(restoreDefaults: true))
                .settingsHelp(Text("Preview Automatic, 2 CPUs, 64 MB, Xe10, PC-9801-86 and primary IDE. Keep PCI and configured drives. Choose Apply to save."))
                if matches {
                    Label("Settings match", systemImage: "checkmark.circle")
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Button("Cancel") { dismiss() }.keyboardShortcut(.cancelAction)
                Button("Apply") {
                    if let profile { model.applyWindows2000(profile, selection: selection) }
                    dismiss()
                }
                .disabled(next == nil || matches || model.isSwitchingRSBackend)
                .keyboardShortcut(.defaultAction)
            }
        }
        .padding(24)
        .frame(width: 520)
        .fixedSize(horizontal: false, vertical: true)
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
            : Text("For multiple CPUs choose RS-CPU (IA-32), a PC-9801VX or VM compatibility model and the emulated BIOS. Other profiles run with one CPU."))
        if supportsMP && count.wrappedValue == 1 {
            Toggle("Keep APIC enabled with one CPU", isOn: editor.bool("rs_apic"))
                .settingsHelp(Text("Turn this on for MPS guests, including Windows 2000 installed with two CPUs. Two or more CPUs always use APIC. Reset to apply."))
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
            if count.wrappedValue > 1 && status.processors == 1 && !model.resetPending {
                Label("Multiple CPUs require RS-CPU (IA-32) and the emulated PC-98 BIOS.", systemImage: "info.circle")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }
}
