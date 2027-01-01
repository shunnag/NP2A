//
// MachinePane.swift: the Machine pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// The model, CPU, memory, start-up, calendar and PCI settings (NP2kai for
/// Windows: the Configure dialog, Emulate > Memory, Other > ITF work and
/// Fast memcheck, the Calendar dialog and the PCI dialog).
struct MachinePane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var calendarDate = Date()
    @State private var showWindows2000 = false

    /// The machine type whose settings the pane shows.
    private var catalog: CoreCatalog { editor.catalog }

    private var restoreMessage: LocalizedStringResource {
        guard catalog.hasFeature(.rs) else {
            return "The changes take effect when the machine is reset. The machine's clock is then set to the Mac's date and time again."
        }
        if editor.settings[bool: "USE98PCI"] {
            return "Restoring Machine defaults turns off PCI. If Windows was installed with PCI, cancel and use Review 2-CPU Setup to keep it enabled."
        }
        return "Restores Automatic, 2 CPUs, 64 MB and the built-in BIOS. Shut down Windows before resetting. The clock will follow the Mac again."
    }

    var body: some View {
        Form {
            // Outside the settings, which wait for the machine: the machine
            // type can be changed after a failed start too.
            MachineTypeSection(model: model)
            if catalog.hasFeature(.rs) {
                RSExecutionSection(model: model)
                    .disabled(!editor.isLoaded)
            }
            machineSettings
                .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .sheet(isPresented: $showWindows2000) {
            RSWindows2000Sheet(model: model, editor: editor)
        }
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .machine, model: model, editor: editor,
                               resetMessage: "Changes take effect when the machine is reset.",
                               restoreMessage: restoreMessage)
        }
        .modifier(SettingsPaneHeight())
        // The running clock, again when the mode or the offset changes
        // and after a reset (which applies the offset).
        .task(id: "\(editor.isLoaded) \(editor.settings[bool: "calendar"]) \(editor.settings[number: "CAL_VOFS"]) \(model.resetCount)") {
            await loadCalendar()
        }
    }

    private var machineSettings: some View {
        Group {
            Section("CPU and memory", scope: .machine(editor.kind)) {
                if catalog.cpuPresets.isEmpty {
                    // The PC-9801 machine: the 80286, or the V30 that DIP
                    // switch SW3-8 selects (MachineSettings.selectsV30) [D9];
                    // the pane's Restore Defaults restores that switch.
                    // (The same label as the PC-9821 machine's CPU type.)
                    Picker("CPU type", selection: $editor.settings.selectsV30) {
                        Text("Intel 80286").tag(false)
                        Text("NEC V30").tag(true)
                    }
                    .settingsHelp(Text("With the V30 there is no extended memory (DIP switch SW3-8)."))
                } else {
                    Picker("CPU type", selection: cpuPresetBinding) {
                        ForEach(Array(catalog.cpuPresets.enumerated()), id: \.offset) { index, name in
                            Text(name).tag(Optional(index))
                        }
                        if cpuPreset == nil {
                            Text("Custom (see Advanced)").tag(Int?.none)
                        }
                    }
                    .settingsHelp(Text("The CPU type controls what PC-98 software sees after a reset. Try an older model for software that checks the CPU."))
                }
                if catalog.has("rs_cpus") {
                    RSProcessorsRow(model: model, editor: editor,
                                    supportsMP: rsProfile && editor.settings.model != .epson)
                    LabeledContent("Windows 2000") {
                        Button("Review 2-CPU Setup…") { showWindows2000 = true }
                            .settingsHelp(Text("Review the configuration or restore the Windows 2000 defaults, including Xe10 graphics and PC-9801-86 sound."))
                    }
                }
                Picker("Base clock", selection: $editor.settings.baseClock) {
                    Text("2.4576 MHz").tag(BaseClock.mhz2_5)
                    Text("1.9968 MHz").tag(BaseClock.mhz2_0)
                }
                .settingsHelp(Text("Use 2.4576 MHz for the PC-9821 and 1.9968 MHz for 8 MHz PC-9801 models. This also sets the timer frequency. Adjust CPU speed with the multiplier."))
                Picker("Multiplier", selection: $editor.settings.multiplier) {
                    ForEach(editor.settings.multiplierChoices(rsProfile: rsProfile), id: \.self) { value in
                        Text("×\(value)").tag(value)
                    }
                }
                .settingsHelp(Text("If sound breaks up or animation flickers, lower the multiplier and reset the machine."))
                LabeledContent("CPU clock") {
                    if editor.settings.effectiveMultiplier != editor.settings.multiplier {
                        Text("×\(editor.settings.effectiveMultiplier)")
                            .foregroundStyle(.secondary)
                    }
                    Text(editor.settings.cpuMHz.formatted(.number.precision(.fractionLength(2))) + " MHz")
                        .monospacedDigit()
                }
                .settingsHelp(Text("This is the target clock for the guest. Lower the multiplier if sound breaks up or software runs too fast. Higher values can slow the whole machine when several CPUs are active."))
                if catalog.fpuTypes.isEmpty {
                    LockedSetting("FPU", mode: .pc9821)
                } else {
                    Picker("FPU", selection: $editor.settings.fpu) {
                        ForEach(FPUType.allCases, id: \.self) { fpu in
                            Text(fpu.isAvailable ? fpuName(fpu) : String(localized: "\(fpuName(fpu)) (not included in this build)"))
                                .tag(fpu)
                                .selectionDisabled(!fpu.isAvailable)
                        }
                    }
                }
                if editor.settings.selectsV30 {
                    LabeledContent("Memory") { Text("640 KB").foregroundStyle(.secondary) }
                        .settingsHelp(Text("The V30 uses only 640 KB. Your extended memory setting is kept for the other CPU."))
                } else {
                    Picker("Memory", selection: $editor.settings.memoryMB) {
                        ForEach(memoryChoices, id: \.self) { mb in
                            if catalog.valueAvailability(mb, for: "ExMemory") == .available {
                                Text(memoryLabel(mb)).tag(mb)
                            } else {
                                Text("\(memoryLabel(mb)) (PC-9821 mode only)").tag(mb)
                                    .selectionDisabled(true)
                            }
                        }
                    }
                }
            }
            Section("Start-up", scope: .machine(editor.kind)) {
                Picker("Compatibility model", selection: $editor.settings.model) {
                    Text("PC-9801VX").tag(PC98Model.vx)
                    Text("PC-9801VM").tag(PC98Model.vm)
                    Text("EPSON PC-286/386").tag(PC98Model.epson)
                }
                .settingsHelp(Text("The model sets compatibility within the current mode. Choosing PC-9801VX or PC-9801VM here does not change machine mode."))
                Toggle("Run the BIOS start-up test (ITF)", isOn: editor.bool("ITF_WORK"))
                Toggle("Fast memory check", isOn: fastMemoryCheck)
                    .dependentRow(on: "Run the BIOS start-up test (ITF)", isOn: editor.settings[bool: "ITF_WORK"])
                if catalog.availability(of: "SYSIOMSK") == .live {
                    Toggle("Always use 16-bit I/O port addressing", isOn: ioDecoding)
                        .settingsHelp(Text("Turn this on before installing Windows 2000. Some older software expects the same device to respond at multiple I/O addresses."))
                    if !ioDecodingIsClear {
                        Text("I/O port mask \(hexLabel(editor.settings[number: "SYSIOMSK"])) (Advanced)")
                            .font(.callout)
                            .foregroundStyle(.secondary)
                    }
                } else {
                    LockedSetting("Always use 16-bit I/O port addressing", mode: .pc9821)
                }
            }
            Section("Calendar", scope: .machine(editor.kind)) {
                Picker("Calendar", selection: editor.bool("calendar")) {
                    Text("The Mac's date and time").tag(true)
                    Text("A date and time of its own").tag(false)
                }
                .pickerStyle(.radioGroup)
                HStack {
                    DatePicker("Date and time", selection: $calendarDate, in: Self.calendarRange,
                               displayedComponents: [.date, .hourAndMinute])
                    Button("Set") { Task { await setCalendar(calendarDate) } }
                    Button("Now") { Task { await setCalendar(Date()) } }
                }
                .unavailableRow(editor.settings[bool: "calendar"],
                                help: Text("Choose “\(String(localized: "A date and time of its own"))” to change this."))
            }
            .settingsHelp(Text("The machine's clock runs on from the date and time you set."))
            if hasPCI {
                Section("PCI", scope: .machine(editor.kind)) {
                    Toggle("PCI bus", isOn: editor.bool("USE98PCI"))
                    Picker("PCI chipset", selection: editor.number("PCI_PCMC")) {
                        Text("Intel 82434LX").tag(0)
                        Text("Intel 82441FX").tag(1)
                        Text("VLSI Wildcat").tag(2)
                    }
                    .dependentRow(on: "PCI bus", isOn: editor.settings[bool: "USE98PCI"])
                    if catalog.has("rs_v2") {
                        Picker("Voodoo2 (3D)", selection: editor.number("rs_v2")) {
                            Text("None").tag(0)
                            Text("1 card · 12 MB").tag(1)
                            Text("2 cards · SLI").tag(2)
                        }
                        .accessibilityIdentifier("rs.voodoo2")
                        .settingsHelp(Text("Adds a 12 MB 3D card alongside the 2D display. Two cards use SLI. Metal runs supported draws automatically. Test the driver on a PCI-ready copy of Windows and shut it down before resetting."))
                        .dependentRow(on: "PCI bus", isOn: editor.settings[bool: "USE98PCI"])
                        if editor.settings[bool: "USE98PCI"] && editor.settings[number: "rs_v2"] > 0 {
                            RSVoodooGuide().padding(.leading, 16)
                        }
                    }
                    Toggle("Use BIOS32 (not recommended)", isOn: editor.bool("P_BIOS32"))
                        .dependentRow(on: "PCI bus", isOn: editor.settings[bool: "USE98PCI"])
                } footer: {
                    Text("Turning on the PCI bus after installing Windows 2000 can prevent startup. Keep the setting used during setup.")
                }
            } else {
                Section { LockedSetting("PCI bus", mode: .pc9821) }
            }
        }
    }

    // MARK: CPU type

    private var hasPCI: Bool { catalog.availability(of: "USE98PCI") == .live }

    /// The preset the edited CPUID settings match: follows every change of
    /// them (Restore Defaults, the Advanced pane) at once.
    private var cpuPreset: Int? {
        EmulatorCore.cpuPreset(matching: editor.settings.values, kind: editor.kind)
    }

    /// Choosing a type writes its CPUID settings to the editor, which
    /// commits them as any other change.
    private var cpuPresetBinding: Binding<Int?> {
        Binding(get: { cpuPreset }, set: { index in
            guard let index, index != cpuPreset,
                  let values = EmulatorCore.cpuPresetSettings(index, kind: editor.kind) else { return }
            for (key, value) in values {
                editor.settings[value: key] = value
            }
        })
    }

    // MARK: Start-up

    /// NP2kai for Windows' Fast memcheck: 8 times as fast, or 1.
    private var fastMemoryCheck: Binding<Bool> {
        Binding(get: { editor.settings[number: "memckspd"] > 1 },
                set: { editor.settings[number: "memckspd"] = $0 ? 8 : 1 })
    }

    /// Turning this off uses the core's original mask, even though the RS
    /// app starts with the 16-bit setting enabled.
    private var ioDecoding: Binding<Bool> {
        Binding(get: { editor.settings[number: "SYSIOMSK"] == 0xff00 },
                set: { on in
                    let off = EmulatorCore.settingDefault("SYSIOMSK", kind: editor.kind).flatMap { SettingValue.number($0, for: "SYSIOMSK") } ?? 0
                    editor.settings[number: "SYSIOMSK"] = on ? 0xff00 : off
                })
    }

    /// Whether SYSIOMSK is FF00h or has a high byte of 0: the values the
    /// toggle shows.
    private var ioDecodingIsClear: Bool {
        let value = editor.settings[number: "SYSIOMSK"]
        return value == 0xff00 || value >> 8 == 0
    }

    // MARK: Calendar

    /// The dates the core's calendar takes (np2a_calendar_set: 1980-2079).
    static let calendarRange: ClosedRange<Date> = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let start = calendar.date(from: DateComponents(year: 1980, month: 1, day: 1)) ?? .distantPast
        let end = calendar.date(from: DateComponents(year: 2079, month: 12, day: 31, hour: 23, minute: 59)) ?? .distantFuture
        return start...end
    }()

    private func loadCalendar() async {
        guard editor.isLoaded, model.session.kind == editor.kind,
              let value = try? await model.session.calendar(), !Task.isCancelled else { return }
        let components = DateComponents(year: value.year, month: value.month, day: value.day,
                                        hour: value.hour, minute: value.minute, second: value.second)
        if let date = Calendar(identifier: .gregorian).date(from: components) {
            calendarDate = date
        }
    }

    private func setCalendar(_ date: Date) async {
        let c = Calendar(identifier: .gregorian).dateComponents([.year, .month, .day, .hour, .minute, .second], from: date)
        await model.setCalendar(EmulatorDateTime(year: c.year ?? 1980, month: c.month ?? 1, day: c.day ?? 1,
                                                 hour: c.hour ?? 0, minute: c.minute ?? 0, second: c.second ?? 0))
        await loadCalendar()
    }

    // MARK: Lists

    private func fpuName(_ fpu: FPUType) -> String {
        switch fpu {
        case .softFloat: String(localized: "Berkeley SoftFloat (80-bit)")
        case .dosBox: String(localized: "DOSBox (64-bit)")
        case .dosBox2: String(localized: "DOSBox with 64-bit integers")
        }
    }

    private var rsProfile: Bool {
        catalog.hasFeature(.rs) && cpuPreset.map { catalog.cpuPresets[$0] == "RS-CPU (IA-32)" } == true
    }

    private var memoryChoices: [Int] {
        var values = catalog.memoryChoices
        if !values.contains(editor.settings.memoryMB) { values.append(editor.settings.memoryMB) }
        return values.sorted()
    }

    private func memoryLabel(_ mb: Int) -> String {
        // 640 KB of main memory plus the extended memory.
        if mb == 0 { return String(localized: "640 KB") }
        let total = Double(mb) + 0.6
        return total.formatted(.number.precision(.fractionLength(1))) + " MB"
    }
}
