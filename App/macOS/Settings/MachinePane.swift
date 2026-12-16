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
    @State private var cpuPreset: Int?
    /// Whether the core told which preset the CPUID settings match (it
    /// cannot while the machine is not running): until then the picker
    /// shows no CPU type rather than Custom.
    @State private var cpuPresetKnown = false
    @State private var calendarDate = Date()

    var body: some View {
        Form {
            Section {
                Picker("Model", selection: $editor.settings.model) {
                    Text("PC-9801VX").tag(PC98Model.vx)
                    Text("PC-9801VM").tag(PC98Model.vm)
                    Text("EPSON PC-286/386").tag(PC98Model.epson)
                }
                Picker("CPU type", selection: cpuPresetBinding) {
                    ForEach(Array(EmulatorCore.cpuPresets.enumerated()), id: \.offset) { index, name in
                        Text(name).tag(Optional(index))
                    }
                    if cpuPreset == nil {
                        if cpuPresetKnown {
                            Text("Custom (see Advanced)").tag(Int?.none)
                        } else {
                            Text(verbatim: "—").tag(Int?.none)
                        }
                    }
                }
                Picker("Base clock", selection: $editor.settings.baseClock) {
                    Text("2.4576 MHz").tag(BaseClock.mhz2_5)
                    Text("1.9968 MHz").tag(BaseClock.mhz2_0)
                }
                Picker("Multiplier", selection: $editor.settings.multiplier) {
                    ForEach(multipliers, id: \.self) { value in
                        Text("×\(value)").tag(value)
                    }
                }
                LabeledContent("CPU clock") {
                    Text(editor.settings.cpuMHz.formatted(.number.precision(.fractionLength(2))) + " MHz")
                        .monospacedDigit()
                }
                Picker("FPU", selection: $editor.settings.fpu) {
                    // Types this build does not include are shown but cannot
                    // be chosen.
                    ForEach(FPUType.allCases, id: \.self) { fpu in
                        Text(fpu.isAvailable ? fpuName(fpu) : String(localized: "\(fpuName(fpu)) (not included in this build)"))
                            .tag(fpu)
                            .selectionDisabled(!fpu.isAvailable)
                    }
                }
                Picker("Memory", selection: $editor.settings.memoryMB) {
                    ForEach(memoryChoices, id: \.self) { mb in
                        Text(memoryLabel(mb)).tag(mb)
                    }
                }
            }
            Section("Start-up") {
                Toggle("Run the BIOS start-up test (ITF)", isOn: editor.bool("ITF_WORK"))
                Toggle("Fast memory check", isOn: fastMemoryCheck)
                    .disabled(!editor.settings[bool: "ITF_WORK"])
                Toggle("Always use 16-bit I/O port addressing (PC-9821)", isOn: ioDecoding)
                if !ioDecodingIsClear {
                    Text("I/O port mask \(hexLabel(editor.settings[number: "SYSIOMSK"])) (Advanced)")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
            }
            Section {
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
                .disabled(editor.settings[bool: "calendar"])
            } header: {
                Text("Calendar")
            } footer: {
                Text("The machine's clock runs on from the date and time you set.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section("PCI") {
                Toggle("PCI bus", isOn: editor.bool("USE98PCI"))
                Picker("PCI chipset", selection: editor.number("PCI_PCMC")) {
                    Text("Intel 82434LX").tag(0)
                    Text("Intel 82441FX").tag(1)
                    Text("VLSI Wildcat").tag(2)
                }
                .disabled(!editor.settings[bool: "USE98PCI"])
                Toggle("Use BIOS32 (not recommended)", isOn: editor.bool("P_BIOS32"))
                    .disabled(!editor.settings[bool: "USE98PCI"])
            }
        }
        .formStyle(.grouped)
        .disabled(!editor.isLoaded)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .machine, model: model, editor: editor,
                               resetMessage: "Changes take effect when the machine is reset.",
                               restoreMessage: "The changes take effect when the machine is reset. The calendar follows the Mac's clock again.")
        }
        .modifier(SettingsPaneHeight())
        .task(id: cpuSignature) {
            do {
                cpuPreset = try await model.session.currentCPUPreset()
                cpuPresetKnown = true
            } catch {
                cpuPreset = nil
                cpuPresetKnown = false
                #if DEBUG
                // Previews run no machine: they show the type the core
                // reports for its defaults (SettingsPreviews).
                if let preview = Self.previewCPUPreset {
                    cpuPreset = preview
                    cpuPresetKnown = true
                }
                #endif
            }
        }
        .task(id: editor.settings[bool: "calendar"]) {
            await loadCalendar()
        }
    }

    // MARK: CPU type

    #if DEBUG
    /// The CPU type previews show (they run no machine to ask).
    static var previewCPUPreset: Int?
    #endif

    /// The CPUID settings, to look up the CPU type again when they change.
    private var cpuSignature: String {
        SettingsPane.cpuPresetKeys.map { editor.settings[value: $0] ?? "" }.joined(separator: ",")
    }

    private var cpuPresetBinding: Binding<Int?> {
        Binding(get: { cpuPreset }, set: { index in
            guard let index, index != cpuPreset else { return }
            cpuPreset = index
            Task { await model.applyCPUPreset(index) }
        })
    }

    // MARK: Start-up

    /// NP2kai for Windows' Fast memcheck: 8 times as fast, or 1.
    private var fastMemoryCheck: Binding<Bool> {
        Binding(get: { editor.settings[number: "memckspd"] > 1 },
                set: { editor.settings[number: "memckspd"] = $0 ? 8 : 1 })
    }

    /// SYSIOMSK: the high byte widens the decoding of the system ports
    /// (iocore.c). NP2kai for Windows sets FF00h or 0000h; off restores the
    /// default, whose high byte is 0 as well.
    private var ioDecoding: Binding<Bool> {
        Binding(get: { editor.settings[number: "SYSIOMSK"] == 0xff00 },
                set: { on in
                    let off = EmulatorCore.settingDefault("SYSIOMSK").flatMap { SettingValue.number($0, for: "SYSIOMSK") } ?? 0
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
        guard let value = try? await model.session.calendar() else { return }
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

    private var multipliers: [UInt32] {
        var values = MachineSettings.multiplierChoices
        if !values.contains(editor.settings.multiplier) { values.append(editor.settings.multiplier) }
        return values.sorted()
    }

    private var memoryChoices: [Int] {
        var values = MachineSettings.memoryChoices
        if !values.contains(editor.settings.memoryMB) { values.append(editor.settings.memoryMB) }
        return values.sorted()
    }

    private func memoryLabel(_ mb: Int) -> String {
        // 640 KB of main memory plus the extended memory.
        let total = Double(mb) + 0.6
        return total.formatted(.number.precision(.fractionLength(1))) + " MB"
    }
}
