//
// MIDIPreviews.swift: previews of the MIDI rows of Settings > Devices and
// Sound in each state of the SoundFont.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if DEBUG
import NP2Kit
import SwiftUI

/// A Devices or Sound pane whose settings are the defaults with the MIDI
/// boards on or off, showing the MIDI output as given (previews start no
/// machine). The whole pane, from the top.
private struct MIDIPanePreview: View {
    enum Pane { case devices, sound }
    let pane: Pane
    let model: AppModel

    init(_ pane: Pane = .devices, boards: Bool = true, soundFont: MIDIStatus.SoundFontState = .none,
         problem: MIDIStatus.Problem = .none, fileName: String? = nil) {
        SettingsWindowLayout.shared.maxPaneHeightOverride = 20_000
        let model = AppModel(preview: true, machineType: .pc9821)
        var settings = CoreCatalog(.pc9821).appDefaults
        settings[bool: "USEMPU98"] = boards
        settings[bool: "USE_SMPU"] = boards
        if let fileName {
            settings[text: "sf2_file"] = "/Users/Shared/SoundFonts/" + fileName
            model.soundFonts.remember(path: settings[text: "sf2_file"])
        }
        model.settingsEditor.load(settings)
        var summary = MIDISummary()
        summary.soundFont = soundFont
        summary.problem = problem
        if boards {
            summary.boards = [.mpu98II, .smpuA, .smpuB]
        }
        if soundFont == .loaded {
            summary.name = "Test Bank"
            summary.ports = summary.boards
        }
        model.midiDisplayForPreview = MIDIDisplay(summary: summary, fileName: fileName,
                                                  fileSize: fileName == nil ? nil : 31_457_280)
        self.pane = pane
        self.model = model
    }

    var body: some View {
        Group {
            switch pane {
            case .devices: DevicesPane(model: model, editor: model.settingsEditor)
            case .sound: SoundPane(model: model, editor: model.settingsEditor)
            }
        }
        .frame(width: 680)
        .frame(width: 680, height: 1180, alignment: .top)
        .clipped()
    }
}

#Preview("Devices MIDI, No SoundFont") { MIDIPanePreview() }
#Preview("Devices MIDI, Loaded") { MIDIPanePreview(soundFont: .loaded, fileName: "Instruments.sf2") }
#Preview("Devices MIDI, Unusable") {
    MIDIPanePreview(soundFont: .unusable, problem: .unsupported, fileName: "Instruments.sf2")
}
#Preview("Devices MIDI, Boards Off") { MIDIPanePreview(boards: false) }
#Preview("Sound, MIDI Volume") { MIDIPanePreview(.sound) }
#endif
