//
// SoundPane.swift: the Sound pane of the Settings window and its Board
// Options sheet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// Output, the sound board and its options, the mixer and the beep (NP2kai
/// for Windows: Emulate > Sound board, Sound option, the Mixer page, Beep and
/// Fix beep PCM offset, Seek sound, JastSound).
struct SoundPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor
    @State private var showBoardOptions = false

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Output", scope: .shared) {
                LabeledContent("Volume") {
                    Slider(value: $preferences.volume, in: 0...1)
                }
                Toggle("Mute", isOn: $preferences.isMuted)
            }
            Section("Sound board", scope: .machine(editor.kind)) {
                Picker("Board", selection: $editor.settings.soundBoardID) {
                    // Boards this build cannot emulate (the Sound Blaster 16
                    // ones when built with NP2A_SB16=0) are shown but cannot
                    // be chosen.
                    ForEach(SoundBoard.all) { board in
                        Text(boardName(board)).tag(board.id)
                            .selectionDisabled(!board.isAvailable(in: editor.kind))
                    }
                    let current = editor.settings.soundBoardID
                    if !SoundBoard.all.contains(where: { $0.id == current }) {
                        Text(String(format: "0x%02X", current)).tag(current)
                    }
                }
                .settingsHelp(Text("PC-9801 in a board name identifies the hardware. Choosing a board does not change machine mode."))
                Button("Board Options…") { showBoardOptions = true }
                    .disabled(BoardSection.sections(forBoard: editor.settings.soundBoardID).allSatisfy { $0.keys.isEmpty })
                // The MIDI boards' notes are in Devices.
                BoardResourceNotesView(notes: BoardResources.notes(editor.settings.values).filter { note in
                    note.boards.contains { !$0.isMIDIBoard }
                })
                if editor.settings.useFMGen != nil,
                   SoundBoard.all.first(where: { $0.id == editor.settings.soundBoardID })?.hasOPN == true {
                    Picker("FM and SSG engine", selection: Binding(
                        get: { editor.settings.useFMGen ?? false },
                        set: { editor.settings.useFMGen = $0 }
                    )) {
                        Text(verbatim: "ymfm-fix").tag(false)
                        Text(verbatim: "fmgen").tag(true)
                    }
                    .pickerStyle(.segmented)
                    .settingsHelp(Text("Applies to OPN chips after reset. OPL3 always uses ymfm-fix. Loading a state restores the engine it was saved with."))
                }
            }
            .disabled(!editor.isLoaded)
            Section("Mixer", scope: .machine(editor.kind)) {
                volume("FM", \.fmVolume)
                volume("SSG", \.ssgVolume)
                volume("ADPCM", \.adpcmVolume)
                volume("PCM", \.pcmVolume)
                volume("Rhythm", \.rhythmVolume)
                if editor.hasCDAudio {
                    LabeledContent("CD-DA") {
                        Slider(value: editor.double("DAVOLUME"), in: 0...255)
                    }
                } else {
                    LockedSetting("CD-DA", mode: .pc9821)
                }
                // The built-in synthesizer of the MIDI boards (Devices).
                if editor.has("volume_V") {
                    let level = editor.settings[number: "volume_V"]
                    LabeledContent("MIDI") {
                        Slider(value: editor.double("volume_V"), in: 0...128)
                            .accessibilityValue(Text(verbatim: "\(level) / 128"))
                    }
                    .settingsHelp(Text("MIDI volume \(level) of 128. 64 is the standard level. 128 doubles the gain."))
                } else {
                    LabeledContent("MIDI") {
                        Slider(value: .constant(64), in: 0...128)
                    }
                    .unavailableRow(true, help: Text("This build has no MIDI synthesizer."))
                }
                HStack {
                    Spacer()
                    Button("Mixer Preset 1") { editor.applyMixerPreset(ssg: 64, pcm: 64) }
                        .settingsHelp(editor.hasCDAudio ? Text("Set CD-DA to 128 and all other mixer channels to 64.")
                                                       : Text("Set all mixer channels to 64."))
                    Button("Mixer Preset 2") { editor.applyMixerPreset(ssg: 25, pcm: 90) }
                        .help("SSG at 25 and PCM at 90, the others as in preset 1")
                }
            }
            .disabled(!editor.isLoaded)
            Section("Beep", scope: .machine(editor.kind)) {
                Picker("Beep volume", selection: $editor.settings.beepVolume) {
                    Text("Off").tag(0)
                    Text("Low").tag(1)
                    Text("Medium").tag(2)
                    Text("High").tag(3)
                }
                Toggle("Correct the offset of the PCM beep", isOn: editor.bool("NBEEPOFS"))
            }
            .disabled(!editor.isLoaded)
            Section("Other sounds", scope: .machine(editor.kind)) {
                Group {
                    Toggle("Floppy drive seek sound", isOn: editor.bool("Seek_Snd"))
                    LabeledContent("Seek sound volume") {
                        Slider(value: editor.double("Seek_Vol"), in: 0...100)
                    }
                    Toggle("JastSound (PCM through the printer port)", isOn: .constant(false))
                }
                .unsupportedRow()
                UnsupportedNote()
            }
            Section("Mixing", scope: .machine(editor.kind)) {
                Picker("Sample rate", selection: $editor.settings.sampleRate) {
                    ForEach(MachineSettings.sampleRateChoices, id: \.self) { rate in
                        Text("\(rate) Hz").tag(rate)
                    }
                }
                NumberFieldRow(title: "Core buffer", value: $editor.settings.bufferMilliseconds, range: 20...1000,
                               step: 10, unit: "ms")
            }
            .disabled(!editor.isLoaded)
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            // The volumes take effect at once.
            SettingsPaneFooter(pane: .sound, model: model, editor: editor)
        }
        .modifier(SettingsPaneHeight())
        .onChange(of: preferences.volume) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.isMuted) { _, _ in model.applyPreferences() }
        .sheet(isPresented: $showBoardOptions) {
            BoardOptionsSheet(editor: editor, boardID: editor.settings.soundBoardID)
        }
    }

    private func boardName(_ board: SoundBoard) -> String {
        let name = board.name.isEmpty ? String(localized: "None") : board.displayName
        return board.isAvailable(in: editor.kind) ? name : String(localized: "\(name) (not included in this build)")
    }

    private func volume(_ title: LocalizedStringKey, _ keyPath: WritableKeyPath<MachineSettings, Int>) -> some View {
        LabeledContent(title) {
            Slider(value: Binding(get: { Double(editor.settings[keyPath: keyPath]) },
                                  set: { editor.settings[keyPath: keyPath] = Int($0) }), in: 0...128)
        }
    }
}

extension MachineSettingsEditor {
    fileprivate var hasCDAudio: Bool { catalog.availability(of: "DAVOLUME") == .live }

    /// The two Windows mixer presets, with MIDI at NP2A's reference level.
    func applyMixerPreset(ssg: Int, pcm: Int) {
        var settings = self.settings
        settings.fmVolume = 64
        settings.ssgVolume = ssg
        settings.adpcmVolume = 64
        settings.pcmVolume = pcm
        settings.rhythmVolume = 64
        if hasCDAudio { settings[number: "DAVOLUME"] = 128 }
        if let level = catalog.defaultValue("volume_V") {
            settings[text: "volume_V"] = level
        }
        self.settings = settings
    }
}

/// The jumpers, DIP switches and options of the sound board, one section
/// for each board it has (NP2kai for Windows: the pages of the Sound option
/// dialog). The encodings are in NP2Kit's BoardOptions.
struct BoardOptionsSheet: View {
    @Bindable var editor: MachineSettingsEditor
    let boardID: UInt8

    private var sections: [BoardSection] {
        BoardSection.sections(forBoard: boardID).filter { !$0.keys.isEmpty }
    }

    /// The board, as the Sound pane's menu names it.
    private var boardName: String {
        SoundBoard.all.first { $0.id == boardID }?.displayName ?? String(format: "0x%02X", boardID)
    }

    var body: some View {
        SettingsSheet(title: "Options for \(boardName)", restoreTitle: "Restore Board Defaults",
                      editor: editor, machineDefaults: BoardSection.restoringDefaults(forBoard: boardID, in: editor.settings)) {
            let notes = BoardResources.notes(editor.settings.values).filter { note in
                note.boards.contains { !$0.isMIDIBoard }
            }
            if !notes.isEmpty {
                Section {
                    BoardResourceNotesView(notes: notes)
                }
            }
            ForEach(sections) { section in
                Section(title(section)) {
                    content(section)
                }
            }
            Section {
                EmptyView()
            } footer: {
                Text("Changes take effect when the machine is reset.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }

    private func title(_ section: BoardSection) -> String {
        switch section {
        case .pc9801_14: "PC-9801-14"
        case .pc9801_26K: "PC-9801-26K"
        case .pc9801_86: "PC-9801-86"
        case .pc9801_118: "PC-9801-118"
        case .mateXPCM: "Mate-X PCM"
        case .soundBlaster16: "Sound Blaster 16"
        case .speakBoard: boardID == 0x24 ? "Speak Board" : boardName
        case .waveStar: "WaveStar"
        }
    }

    @ViewBuilder
    private func content(_ section: BoardSection) -> some View {
        switch section {
        case .pc9801_14:
            let names = [String(localized: "Left"), String(localized: "Right"), "f2", "f4", "f8", "f16"]
            ForEach(names.indices, id: \.self) { index in
                LabeledContent(names[index]) {
                    Slider(value: Binding(get: { Double(editor.byte("SND14vol", index).wrappedValue) },
                                          set: { editor.byte("SND14vol", index).wrappedValue = Int($0.rounded()) }),
                           in: 0...15, step: 1)
                }
            }
        case .pc9801_26K:
            jumpers26("opt26BRD")
        case .pc9801_86:
            switches86
        case .pc9801_118:
            // What the core makes of the settings (BoardResources.board118):
            // next to a PC-9801-86 it moves the port and the PCM interrupt
            // off the 86's, and the FM timer follows the PCM interrupt.
            let board = BoardResources.board118(editor.settings.values)
            let with86 = board?.withPC9801_86 ?? false
            picker("I/O port", "opt118io", BoardChoices.ioPorts118,
                   effective: board.map { .value(hexLabel($0.ioPort)) }) { hexLabel($0) }
            picker("Sound ID", "opt118id", BoardChoices.soundIDs118) { "\($0 >> 4)x" }
            picker("DMA channel", "opt118dm", BoardChoices.dma118) { "\($0)" }
            // Next to the 86 the choice does nothing: the caption says why.
            picker("FM interrupt", "opt118if", BoardChoices.fmInterrupts118,
                   effective: board.map { effective(irq: $0.fmInterrupt) },
                   reason: with86 ? Text("With the PC-9801-86, the FM sound uses the PCM interrupt.") : nil,
                   label: interrupt)
                .unavailableRow(with86)
            picker("PCM interrupt", "opt118ip", BoardChoices.pcmInterrupts118,
                   effective: board.map { effective(irq: $0.pcmInterrupt) }, label: interrupt)
            picker("MIDI interrupt", "opt118im", BoardChoices.midiInterrupts118) {
                $0 == 255 ? String(localized: "None") : interrupt($0)
            }
            Toggle(isOn: Binding(get: { editor.settings[number: "opt118ro"] != 0 },
                                 set: { editor.settings[number: "opt118ro"] = $0 ? 1 : 0 })) {
                Text("ROM")
                if with86 {
                    Text("With the PC-9801-86, the core loads only the PC-9801-86's ROM.")
                }
            }
            .unavailableRow(with86)
        case .mateXPCM:
            picker("Sound ID", "optwssid", BoardChoices.soundIDs118) { "\($0 >> 4)x" }
            picker("DMA channel", "optwssdm", BoardChoices.dma118) { "\($0)" }
            picker("Interrupt", "optwssip", BoardChoices.pcmInterrupts118,
                   effective: effective(irq: BoardResources.cs4231IRQ(editor.settings[number: "optwssip"])),
                   label: interrupt)
        case .soundBlaster16:
            picker("I/O port", "optsb16p", BoardChoices.ioPortsSB16) { hexLabel(0x2000 + $0) }
            picker("DMA channel", "optsb16d", BoardChoices.dma03) { "\($0)" }
            picker("Interrupt", "optsb16i", BoardChoices.interruptsSB16, label: interrupt)
        case .speakBoard:
            let ports = BoardSection.fixedOPNPorts(forBoard: boardID)
            jumpers26("optSPBRD", fixedPorts: ports)
            if ports.isEmpty {
                Toggle("Reverse the channels", isOn: editor.bool("optSPB_X"))
            }
            let fmgen = editor.settings.useFMGen == true
            let vrHelp = Text("Select ymfm-fix to use the board’s volume controls (VR).")
            let vrOn = editor.settings[number: "optSPBVR"] & 3 != 0
            Toggle("Left volume control (VR)", isOn: vr { $0.left } set: { $0.left = $1 })
                .unavailableRow(fmgen, help: vrHelp)
            Toggle("Right volume control (VR)", isOn: vr { $0.right } set: { $0.right = $1 })
                .unavailableRow(fmgen, help: vrHelp)
            LabeledContent("Volume control level") {
                Slider(value: editor.double("optSPBVL"), in: 0...24, step: 1)
            }
            .unavailableRow(fmgen || !vrOn, help: fmgen ? vrHelp : Text("Turn on the left or right volume control (VR)."))
        case .waveStar:
            picker("I/O port", "optwsio", BoardChoices.ioPortsWaveStar) { hexLabel($0) }
            picker("DMA channel", "optwsdm", BoardChoices.dma03) { "\($0)" }
            picker("Interrupt", "optwsirq", BoardChoices.interruptsWaveStar, label: interrupt)
            Toggle("Plug and Play", isOn: editor.bool("optwspnp"))
            Toggle("PC-9801-86 compatible PCM", isOn: editor.bool("optwspcm"))
        }
    }

    private func interrupt(_ irq: Int) -> String {
        BoardChoices.interruptName(irq: irq)
    }

    /// What the core uses instead of a picker's choice.
    private enum Effective {
        /// A value, as the picker names it.
        case value(String)
        /// No interrupt at all.
        case noInterrupt
    }

    /// The interrupt the core raises, or none.
    private func effective(irq: Int?) -> Effective {
        irq.map { .value(interrupt($0)) } ?? .noInterrupt
    }

    /// A list of values of a number setting; a value not in the list is
    /// shown too. effective: what the core uses instead, shown under the
    /// title when it differs from the choice. reason: why the choice does
    /// nothing, shown there instead.
    private func picker(_ title: LocalizedStringKey, _ key: String, _ values: [Int], effective: Effective? = nil,
                        reason: Text? = nil, label: @escaping (Int) -> String) -> some View {
        let current = editor.settings[number: key]
        let shown = values.contains(current) ? values : values + [current]
        let note: Text? = if let reason { reason } else {
            switch effective {
            case .value(let name) where name != label(current): Text("Uses \(name) instead.")
            case .noInterrupt: Text("Raises no interrupt.")
            default: nil
            }
        }
        return Picker(selection: editor.number(key)) {
            ForEach(shown, id: \.self) { value in
                Text(label(value)).tag(value)
            }
        } label: {
            Text(title)
            if let note {
                note
            }
        }
    }

    // MARK: Jumpers and switches

    @ViewBuilder
    private func jumpers26(_ key: String, fixedPorts: [Int] = []) -> some View {
        let jumpers = Binding<Jumpers26>(get: { Jumpers26(UInt8(clamping: editor.settings[number: key])) },
                                         set: { editor.settings[number: key] = Int($0.byte) })
        if fixedPorts.isEmpty {
            Picker("I/O port", selection: jumpers.ioPort) {
                ForEach(Jumpers26.ioPorts, id: \.self) { Text(hexLabel(Int($0))).tag($0) }
            }
        } else {
            LabeledContent("I/O ports") {
                Text(verbatim: fixedPorts.map { hexLabel($0) }.joined(separator: " · "))
                    .monospacedDigit()
            }
            .settingsHelp(Text("All of these sound ports are active at the same time."))
        }
        Picker("Interrupt", selection: jumpers.interrupt) {
            Text("INT0").tag(Jumpers26.Interrupt.int0)
            Text("INT41").tag(Jumpers26.Interrupt.int41)
            Text("INT5").tag(Jumpers26.Interrupt.int5)
            Text("INT6").tag(Jumpers26.Interrupt.int6)
        }
        Picker("ROM", selection: jumpers.rom) {
            Text("C8000h").tag(Jumpers26.ROM.c8000)
            Text("CC000h").tag(Jumpers26.ROM.cc000)
            Text("D0000h").tag(Jumpers26.ROM.d0000)
            Text("D4000h").tag(Jumpers26.ROM.d4000)
            Text("None").tag(Jumpers26.ROM.notConnected)
        }
    }

    @ViewBuilder
    private var switches86: some View {
        let switches = Binding<Switches86>(get: { Switches86(UInt8(clamping: editor.settings[number: "opt86BRD"])) },
                                           set: { editor.settings[number: "opt86BRD"] = Int($0.byte) })
        Picker("I/O port", selection: switches.ioPort) {
            ForEach(Switches86.ioPorts, id: \.self) { Text(hexLabel(Int($0))).tag($0) }
        }
        Toggle("Use an interrupt", isOn: switches.interruptEnabled)
        Picker("Interrupt", selection: switches.interrupt) {
            Text("INT0").tag(Switches86.Interrupt.int0)
            Text("INT41").tag(Switches86.Interrupt.int41)
            Text("INT5").tag(Switches86.Interrupt.int5)
            Text("INT6").tag(Switches86.Interrupt.int6)
        }
        .dependentRow(on: "Use an interrupt", isOn: switches.wrappedValue.interruptEnabled)
        Picker("Sound ID", selection: switches.soundID) {
            // "4x": IDs 40h to 4Fh, as on the board's switch.
            ForEach(0..<8, id: \.self) { Text(verbatim: "\($0)x").tag($0) }
        }
        Toggle("ROM", isOn: switches.hasROM)
    }

    private func vr(_ get: @escaping (SpeakBoardVR) -> Bool, set: @escaping (inout SpeakBoardVR, Bool) -> Void) -> Binding<Bool> {
        Binding(get: { get(SpeakBoardVR(UInt8(clamping: editor.settings[number: "optSPBVR"]))) },
                set: { value in
                    var vr = SpeakBoardVR(UInt8(clamping: editor.settings[number: "optSPBVR"]))
                    set(&vr, value)
                    editor.settings[number: "optSPBVR"] = Int(vr.byte)
                })
    }
}

/// Cautions about the resources of the enabled boards (BoardResources):
/// two boards on one I/O port, interrupt or DMA channel, which the guest may
/// trip over, and what the core moves by itself. They do not stop anything.
extension SoundBoard {
    /// The name shown for the board: the hardware's name, in the catalogue
    /// where it holds parentheses (full-width in Japanese).
    var displayName: String {
        switch id {
        case 0x14: String(localized: "PC-9801-86 + Chibi-oto (ADPCM)")
        case 0x30: String(localized: "PX1 (Spark Board x2)")
        case 0x50: String(localized: "PX2 (Spark Board x2 + 86)")
        default: name
        }
    }
}

struct BoardResourceNotesView: View {
    let notes: [BoardResourceNote]
    /// Only the notes about these boards (nil: all).
    var boards: Set<ExpansionBoard>?

    private var shown: [BoardResourceNote] {
        guard let boards else { return notes }
        return notes.filter { !boards.isDisjoint(with: $0.boards) }
    }

    var body: some View {
        ForEach(Array(shown.enumerated()), id: \.offset) { _, note in
            Label {
                Text(Self.text(note))
                    .fixedSize(horizontal: false, vertical: true)
            } icon: {
                if note.kind == .shared {
                    Image(systemName: "exclamationmark.triangle")
                        .foregroundStyle(.yellow)
                } else {
                    Image(systemName: "info.circle")
                        .foregroundStyle(.secondary)
                }
            }
            .font(.callout)
            .foregroundStyle(.secondary)
        }
    }

    static func text(_ note: BoardResourceNote) -> String {
        let names = note.boards.map(\.name)
        switch note.kind {
        case .shared:
            return String(localized: "\(joined(names)) use \(name(note.resource)) together. Software may not find or drive one of them.")
        case .moved(let resource):
            let other = joined(Array(names.dropFirst()))
            return String(localized: "The \(names.first ?? "") uses \(name(resource)) instead of \(name(note.resource)), which the \(other) has.")
        }
    }

    /// Board names in a sentence: "A and B", "A, B and C" (Japanese
    /// 「AとB」「A、BとC」; the list format would give 「A、B」).
    static func joined(_ names: [String]) -> String {
        guard let last = names.last else { return "" }
        guard names.count > 1 else { return last }
        if names.count == 2 {
            return String(localized: "\(names[0]) and \(last)", comment: "Two board names")
        }
        let head = names.dropLast().joined(separator: String(localized: ", ", comment: "Between board names in a list"))
        return String(localized: "\(head), and \(last)", comment: "Three or more board names: the others, then the last")
    }

    static func name(_ resource: BoardResource) -> String {
        switch resource {
        case .ioPort(let port): String(localized: "I/O port \(hexLabel(port))")
        case .interrupt(let irq): BoardChoices.interruptName(irq: irq)
        case .dma(let channel): String(localized: "DMA channel \(channel)")
        }
    }
}
