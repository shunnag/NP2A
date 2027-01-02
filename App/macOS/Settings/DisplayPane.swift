//
// DisplayPane.swift: the Display pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// How NP2A shows the screen, and the emulated display hardware (NP2kai for
/// Windows: the Screen option dialog's Video, Chip and Timing pages, Screen >
/// Disp vsync and Real palettes, and the Window Accelerator dialog).
struct DisplayPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showAccelerator = false

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Presentation", scope: .shared) {
                Picker("Filter", selection: $preferences.filter) {
                    Text("Sharp Bilinear").tag(ScreenFilter.sharpBilinear)
                    Text("Nearest Neighbor").tag(ScreenFilter.nearest)
                    Text("Bilinear").tag(ScreenFilter.linear)
                }
                Picker("Aspect ratio", selection: $preferences.aspect) {
                    Text("Square Pixels (16:10)").tag(AspectMode.squarePixels)
                    Text("4:3 Display").tag(AspectMode.fourByThree)
                }
                Toggle("Use whole-number scaling in full screen", isOn: $preferences.integerScalingInFullScreen)
            }
            Section("Emulated display", scope: .machine(editor.kind)) {
                Toggle("Skip every other line (scanlines)", isOn: $editor.settings.skipLine)
                LabeledContent("Scanline brightness") {
                    Slider(value: Binding(get: { Double(editor.settings.skipLight) },
                                          set: { editor.settings.skipLight = Int($0) }), in: 0...255)
                }
                .dependentRow(on: "Skip every other line (scanlines)", isOn: editor.settings.skipLine)
                Picker("LCD mode", selection: $editor.settings.lcdMode) {
                    Text("Off").tag(0)
                    Text("LCD").tag(1)
                    Text("LCD, reversed").tag(3)
                }
                Toggle("Draw the screen at the PC-98's vertical sync", isOn: editor.bool("DispSync"))
                Toggle("Palette changes during a frame (raster palettes)", isOn: editor.bool("Real_Pal"))
            }
            .disabled(!editor.isLoaded)
            Section("Graphics chips", scope: .machine(editor.kind)) {
                Picker("Graphic display controller", selection: editor.bool("uPD72020")) {
                    Text("µPD7220").tag(false)
                    Text("µPD72020").tag(true)
                }
                Picker("Vertical sync interrupt (IRQ2)", selection: editor.bool("VSIRQEND")) {
                    Text("Pulse start").tag(false)
                    Text("Pulse end").tag(true)
                }
                .help("Most models use the start. The Xa10/C, Xe10/4 and Xe10/C4 use the end.")
                Toggle("Allow more than 80 columns", isOn: editor.bool("GDCWOVRG"))
                if editor.catalog.availability(of: "USEPEGCP") == .live {
                    Toggle("PEGC plane mode", isOn: editor.bool("USEPEGCP"))
                } else {
                    LockedSetting("PEGC plane mode", mode: .pc9821)
                }
            }
            .disabled(!editor.isLoaded)
            Section("Timing", scope: .machine(editor.kind)) {
                wait("T-RAM wait", index: 0)
                wait("V-RAM wait", index: 2)
                wait("GRCG wait", index: 4)
                LabeledContent("Raster palette timing") {
                    HStack {
                        // Bipolar: the fill starts at 0 (the core's 32).
                        Slider(value: Binding(get: { Double(editor.settings[number: "RPal_tim"] - 32) },
                                              set: { editor.settings[number: "RPal_tim"] = Int($0.rounded()) + 32 }),
                               in: -32...32, step: 1, neutralValue: 0) {
                            Text("Raster palette timing")
                        }
                        .labelsHidden()
                        Text("\(editor.settings[number: "RPal_tim"] - 32)")
                            .monospacedDigit()
                            .frame(width: 32, alignment: .trailing)
                    }
                }
            }
            .disabled(!editor.isLoaded)
            Section("Window accelerator", scope: .machine(editor.kind)) {
                if editor.catalog.has("rs_nd2") {
                    Picker("Board", selection: $editor.settings.rsWindowAccelerator) {
                        Text("Off").tag(RSWindowAccelerator.off)
                        Text(verbatim: "Cirrus").tag(RSWindowAccelerator.cirrus)
                        Text(verbatim: editor.settings.rsUsesPCI3D ? "NPDISP" : "RS-GPU").tag(RSWindowAccelerator.npdisp)
                    }
                    .pickerStyle(.segmented)
                    .settingsHelp(editor.settings.rsUsesPCI3D
                        ? Text("Install the matching Windows driver before switching to NPDISP. For Direct3D 7 use the RS2D and RS3D pair. Shut down Windows before resetting.")
                        : Text("RS-GPU uses NPDISP for the desktop and Metal for 3D. Install the matching driver before switching. Keep the PCI setting used to install Windows."))
                    if editor.settings.rsWindowAccelerator == .npdisp {
                        if editor.settings.rsUsesPCI3D {
                            RSVoodooGuide()
                        } else {
                            RSGPUDriverGuide()
                            RSDriverLink()
                        }
                    } else if editor.settings.rsWindowAccelerator == .cirrus {
                        Button("Window Accelerator Options…") { showAccelerator = true }
                    }
                } else {
                    Toggle("Window accelerator board (Cirrus Logic GD54xx)", isOn: editor.bool("USE_CLGD"))
                    Button("Window Accelerator Options…") { showAccelerator = true }
                }
            }
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .display, model: model, editor: editor)
        }
        .modifier(SettingsPaneHeight())
        .onChange(of: preferences.filter) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.aspect) { _, _ in model.applyPreferences() }
        .sheet(isPresented: $showAccelerator) {
            WindowAcceleratorSheet(editor: editor)
        }
    }

    /// A wait of VRAMwait: bytes 0, 2 and 4 hold the clocks of T-RAM, V-RAM
    /// and GRCG accesses, the byte after each 1 when it is not 0
    /// (ScrOptTimingPage::OnOK in windows/dialog/d_screen.cpp).
    private func wait(_ title: LocalizedStringKey, index: Int) -> some View {
        let binding = Binding<Double>(get: {
            let bytes = editor.settings[bytes: "VRAMwait"]
            return index < bytes.count ? Double(bytes[index]) : 0
        }, set: { value in
            var bytes = editor.settings[bytes: "VRAMwait"]
            guard index + 1 < bytes.count else { return }
            let clocks = UInt8(clamping: Int(value.rounded()))
            bytes[index] = clocks
            bytes[index + 1] = clocks == 0 ? 0 : 1
            editor.settings[bytes: "VRAMwait"] = bytes
        })
        return LabeledContent(title) {
            HStack {
                Slider(value: binding, in: 0...32, step: 1)
                Text("\(Int(binding.wrappedValue))")
                    .monospacedDigit()
                    .frame(width: 32, alignment: .trailing)
            }
        }
    }
}

/// The Cirrus Logic window accelerator (NP2kai for Windows: the Window
/// Accelerator dialog, windows/dialog/d_wab.cpp).
struct WindowAcceleratorSheet: View {
    @Bindable var editor: MachineSettingsEditor

    /// The boards of s_type in d_wab.cpp (CIRRUS_98ID_* in
    /// wab/cirrus_vga_extern.h). Keep the distinct auto-selection IDs
    /// identifiable even where their PCI candidate is unavailable.
    static let boards: [(id: Int, name: String)] = [
        (0x50, String(localized: "\("PC-9821Bp, Bs, Be, Bf") built-in")),
        (0x58, String(localized: "\("PC-9821Xe") built-in")),
        (0x59, String(localized: "\("PC-9821Cb") built-in")),
        (0x5A, String(localized: "\("PC-9821Cf") built-in")),
        (0x5B, String(localized: "\("PC-9821Xe10, Xa7e, Xb10") built-in")),
        (0x5C, String(localized: "\("PC-9821Cb2") built-in")),
        (0x5D, String(localized: "\("PC-9821Cx2") built-in")),
        (0xA0, String(localized: "\("PC-9821 PCI CL-GD5446") built-in")),
        (0x100, "MELCO WAB-S"),
        (0x101, "MELCO WSN-A2F"),
        (0x102, "MELCO WSN-A2F, A4F"),
        (0x200, "I-O DATA GA-98NBI/C"),
        (0x201, "I-O DATA GA-98NBII"),
        (0x202, "I-O DATA GA-98NBIV"),
        (0x60, String(localized: "PC-9801-96 (PC-9801B3-E02)")),
        (0xFFF7, "Xe10, GA-98NBI/C"),
        (0xFFF8, "Xe10, GA-98NBII"),
        (0xFFF9, "Xe10, GA-98NBIV"),
        (0xFFFA, "Xe10, WAB-S"),
        (0xFFFC, "Xe10, WSN-A2F"),
        (0xFFFB, "Xe10, WSN-A4F"),
        (0xFFFD, "Xe10, WAB-S"),
        (0xFFFE, "Xe10, WSN-A2F"),
        (0xFFFF, "Xe10, WSN-A4F"),
    ]

    private func boardName(_ board: (id: Int, name: String)) -> String {
        guard board.id >= 0xFFF7 else { return board.name }
        let pci = editor.kind == .pc9821 && board.id <= 0xFFFC
        let candidates = pci ? board.name + ", PCI" : board.name
        let name = String(localized: "Automatic (\(candidates))")
        return editor.kind == .pc9801 && board.id >= 0xFFFA ? "\(name) · \(hexLabel(board.id))" : name
    }

    static let keys = ["USE_CLGD", "CLGDTYPE", "CLGDFCUR", "WAB_ANSW"]

    var body: some View {
        SettingsSheet(title: "Window Accelerator", restoreTitle: "Restore Accelerator Defaults",
                      keys: Self.keys, editor: editor) {
            Section {
                if !editor.catalog.has("rs_nd2") {
                    Toggle("Window accelerator board (Cirrus Logic GD54xx)", isOn: editor.bool("USE_CLGD"))
                }
                Picker("Board", selection: editor.number("CLGDTYPE")) {
                    ForEach(Self.boards, id: \.id) { board in
                        // The PCI CL-GD5446 needs the PCI bus of PC-9821 mode
                        // (CoreCatalog.valueAvailability).
                        if editor.catalog.valueAvailability(board.id, for: "CLGDTYPE") == .needsPC9821 {
                            Text("\(board.name) (PC-9821 mode only)").tag(board.id)
                                .selectionDisabled(true)
                        } else {
                            Text(boardName(board)).tag(board.id)
                        }
                    }
                    let current = editor.settings[number: "CLGDTYPE"]
                    if !Self.boards.contains(where: { $0.id == current }) {
                        Text(hexLabel(current)).tag(current)
                    }
                }
                .settingsHelp(Text("Model names identify the graphics hardware. Choosing a board does not change machine mode."))
                Toggle("Use a fake hardware cursor", isOn: editor.bool("CLGDFCUR"))
            } footer: {
                Text("Changes take effect when the machine is reset.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section {
                Toggle("Use the analog switch IC (relay sound)", isOn: editor.bool("WAB_ANSW"))
                    .unsupportedRow()
                UnsupportedNote()
            }
        }
    }
}
