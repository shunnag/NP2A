//
// SettingsPreviews.swift: previews of the Settings window's panes and of
// the sheets they open.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if DEBUG
import NP2Kit
import SwiftUI

/// A model whose machine settings are the defaults, as if read from a
/// running core (previews start no machine).
@MainActor
private func previewModel(_ kind: CoreKind = .pc9821,
                          _ change: (inout MachineSettings) -> Void = { _ in }) -> AppModel {
    let model = AppModel(preview: true, machineType: kind)
    var settings = CoreCatalog(kind).appDefaults
    change(&settings)
    model.settingsEditor.load(settings)
    return model
}

/// The Settings window's content with pane selected.
private struct SettingsPreview: View {
    let model: AppModel

    init(_ pane: SettingsPane, search: String = "", model: AppModel = previewModel()) {
        SettingsRouter.shared.selection = pane
        SettingsRouter.shared.advancedSearch = search
        self.model = model
    }

    var body: some View {
        SettingsView(model: model)
    }
}

/// One page of a whole, unscrolled pane (page 0 is its first 700 points):
/// SettingsPreview shows only what fits in the window.
private struct PanePage: View {
    let pane: SettingsPane
    let page: Int
    let model: AppModel
    static let pageHeight: CGFloat = 700

    init(_ pane: SettingsPane, page: Int, model: AppModel = previewModel()) {
        SettingsWindowLayout.shared.maxPaneHeightOverride = 20_000
        self.pane = pane
        self.page = page
        self.model = model
    }

    var body: some View {
        paneView
            .frame(width: 680)
            .offset(y: -CGFloat(page) * Self.pageHeight)
            .frame(width: 680, height: Self.pageHeight, alignment: .top)
            .clipped()
    }

    @ViewBuilder private var paneView: some View {
        let editor = model.settingsEditor
        switch pane {
        case .general: GeneralPane(model: model, editor: editor)
        case .machine: MachinePane(model: model, editor: editor)
        case .display: DisplayPane(model: model, editor: editor)
        case .sound: SoundPane(model: model, editor: editor)
        case .drives: DrivesPane(model: model, editor: editor)
        case .input: InputPane(model: model, editor: editor)
        case .devices: DevicesPane(model: model, editor: editor)
        case .advanced: AdvancedPane(model: model, editor: editor)
        }
    }
}

#Preview("General") { SettingsPreview(.general) }
#Preview("Machine") { SettingsPreview(.machine) }
#Preview("Display") { SettingsPreview(.display) }
#Preview("Sound") { SettingsPreview(.sound) }
#Preview("Sound, 86 + 118 + Sound Blaster 16") {
    SettingsPreview(.sound, model: previewModel { $0[number: "SNDboard"] = 0x46 })
}
#Preview("Drives") { SettingsPreview(.drives) }
#Preview("Machine, PC-9801") { PanePage(.machine, page: 0, model: previewModel(.pc9801)) }
#Preview("Machine, PC-9801 2") { PanePage(.machine, page: 1, model: previewModel(.pc9801)) }
#Preview("Machine, PC-9801 V30") {
    PanePage(.machine, page: 0, model: previewModel(.pc9801) { settings in
        var switches = settings[bytes: "DIPswtch"]
        if switches.count > 2 { switches[2] |= 0x80 }
        settings[bytes: "DIPswtch"] = switches
    })
}
#Preview("Drives, PC-9801") { PanePage(.drives, page: 0, model: previewModel(.pc9801)) }
#Preview("Drives, PC-9801 2") { PanePage(.drives, page: 1, model: previewModel(.pc9801)) }
#Preview("Drives, PC-9801 1.44 MB") {
    PanePage(.drives, page: 1, model: previewModel(.pc9801) { $0[bool: "USE144FD"] = true })
}
#Preview("Advanced, PC-9801 Locked Rows") { SettingsPreview(.advanced, search: "PC-9821", model: previewModel(.pc9801)) }
#Preview("Open Recent, Other Machine Type") {
    let model = previewModel()
    let recents = [
        DiskBookmark(name: "Game.d88", path: "/Users/Shared/PC-98/Game.d88", kind: .floppy, data: Data(), machines: [.pc9801]),
        DiskBookmark(name: "Boot.hdm", path: "/Users/Shared/PC-98/Boot.hdm", kind: .floppy, data: Data(), machines: [.pc9821]),
    ]
    VStack(alignment: .leading) {
        Menu("Open Recent") {
            ForEach(recents) { bookmark in
                RecentImageButton(model: model, bookmark: bookmark) { _ in }
            }
        }
        .fixedSize()
        ForEach(recents) { bookmark in
            RecentImageButton(model: model, bookmark: bookmark) { _ in }
        }
    }
    .padding()
    .frame(width: 360, alignment: .leading)
}
#Preview("Drives, Images Not Opened") {
    let model = previewModel()
    model.setHardDiskForPreview("/Users/Shared/PC-98/Imported.hdi", slot: .ide(0), problem: .noAccess)
    model.setHardDiskForPreview("/Users/Shared/PC-98/Moved.nhd", slot: .scsi(0), problem: .notFound)
    return PanePage(.drives, page: 0, model: model)
}
#Preview("Hard Disk Menu, Image Not Opened") {
    let model = previewModel()
    model.setHardDiskForPreview("/Users/Shared/PC-98/Imported.hdi", slot: .ide(0), problem: .noAccess)
    return VStack(alignment: .leading) {
        Menu(DriveNames.withWarning(DriveNames.slot(.ide(0), path: "/Users/Shared/PC-98/Imported.hdi"))) {
            HardDiskSlotMenuContent(model: model, slot: .ide(0))
        }
        .fixedSize()
        HardDiskSlotMenuContent(model: model, slot: .ide(0))
    }
    .padding()
    .frame(width: 360, alignment: .leading)
}
#Preview("Input") { SettingsPreview(.input) }
#Preview("Devices") { SettingsPreview(.devices) }
#Preview("Devices, Both MPUs") {
    SettingsPreview(.devices, model: previewModel {
        $0[bool: "USEMPU98"] = true
        $0[bool: "USE_SMPU"] = true
    })
}
#Preview("Devices, Sharing a Folder 2") {
    PanePage(.devices, page: 1, model: previewModel {
        $0[bool: "use_hdrv"] = true
        $0[text: "hdrvroot"] = "/Users/Shared/PC-98"
        $0[number: "hdrv_acc"] = 3
    })
}
#Preview("Button Mapping") {
    let model = previewModel()
    GamepadMappingSheet(preferences: model.preferences, editor: model.settingsEditor)
}
#Preview("Advanced") { SettingsPreview(.advanced) }
#Preview("Advanced, Searched") { SettingsPreview(.advanced, search: "フロッピー") }

#Preview("Board Options: 86, 118 and Sound Blaster 16") {
    BoardOptionsSheet(editor: previewModel { $0[number: "SNDboard"] = 0x46 }.settingsEditor, boardID: 0x46)
}

#Preview("Board Options: 86 and 118") {
    BoardOptionsSheet(editor: previewModel { $0[number: "SNDboard"] = 0x68 }.settingsEditor, boardID: 0x68)
        .environment(\.settingsSheetPreviewHeight, 1100)
}

#Preview("Board Options: Mate-X PCM, INT1") {
    BoardOptionsSheet(editor: previewModel {
        $0[number: "SNDboard"] = 0x60
        $0[number: "optwssip"] = 5
    }.settingsEditor, boardID: 0x60)
}

#Preview("Board Options: 86, Interrupt Off") {
    BoardOptionsSheet(editor: previewModel {
        $0[number: "SNDboard"] = 0x04
        var switches = Switches86(UInt8(clamping: $0[number: "opt86BRD"]))
        switches.interruptEnabled = false
        $0[number: "opt86BRD"] = Int(switches.byte)
    }.settingsEditor, boardID: 0x04)
}

#Preview("Board Options: 86 and 118, PCM INT1") {
    BoardOptionsSheet(editor: previewModel {
        $0[number: "SNDboard"] = 0x68
        $0[number: "opt118ip"] = 5
    }.settingsEditor, boardID: 0x68)
        .environment(\.settingsSheetPreviewHeight, 1100)
}

#Preview("Advanced, Locked Rows") { SettingsPreview(.advanced, search: "PC-9821") }
#Preview("Machine, Start-up Test Off") {
    PanePage(.machine, page: 0, model: previewModel { $0[bool: "ITF_WORK"] = false })
}

#Preview("Board Options: 86 and Speak Board") {
    BoardOptionsSheet(editor: previewModel().settingsEditor, boardID: 0x24)
}

#Preview("Board Options: 86, 118 and Sound Blaster 16, Whole") {
    BoardOptionsSheet(editor: previewModel { $0[number: "SNDboard"] = 0x46 }.settingsEditor, boardID: 0x46)
        .environment(\.settingsSheetPreviewHeight, 1500)
}

#Preview("Board Options: 86 and Speak Board, Whole") {
    BoardOptionsSheet(editor: previewModel().settingsEditor, boardID: 0x24)
        .environment(\.settingsSheetPreviewHeight, 1100)
}

#Preview("Board Options: WaveStar") {
    BoardOptionsSheet(editor: previewModel().settingsEditor, boardID: 0x70)
}

#Preview("PC-9861K Switches") {
    PC9861KSheet(editor: previewModel().settingsEditor)
}

#Preview("Window Accelerator Options") {
    WindowAcceleratorSheet(editor: previewModel().settingsEditor)
}

#Preview("IDE Options") {
    IDEOptionsSheet(editor: previewModel().settingsEditor)
}

#Preview("New Disk Image: Floppy") {
    let model = previewModel()
    let _ = { model.newDiskKind = .floppy }()
    NewDiskSheet(model: model)
}

#Preview("New Disk Image: Hard Disk") {
    let model = previewModel()
    let _ = { model.newDiskKind = .hardDisk }()
    NewDiskSheet(model: model)
}

#Preview("New Disk Image: Size Too Large") {
    let model = previewModel()
    let _ = { model.newDiskKind = .hardDisk }()
    NewDiskSheet(model: model, sizeText: "99999")
}

// One page each of the whole panes. A pane at its whole height is shown in
// a frame of fixed height: as the root of a preview window that followed
// its height, the window's title bar inset would go into the pane's
// measured height and back out as the window resized, without end (an
// NSHostingView layout loop). In the app a pane sits in SettingsView's
// TabView, where that inset is constant (the self-test lays out every pane
// at its whole height there).
#Preview("Page: General 1") { PanePage(.general, page: 0) }
#Preview("Page: General 2") { PanePage(.general, page: 1) }
#Preview("Page: Machine 1") { PanePage(.machine, page: 0) }
#Preview("Page: Machine 2") { PanePage(.machine, page: 1) }
#Preview("Page: Display 1") { PanePage(.display, page: 0) }
#Preview("Page: Display 2") { PanePage(.display, page: 1) }
#Preview("Page: Sound 1") { PanePage(.sound, page: 0) }
#Preview("Page: Sound 2") { PanePage(.sound, page: 1) }
#Preview("Page: Drives 1") { PanePage(.drives, page: 0) }
#Preview("Page: Drives 2") { PanePage(.drives, page: 1) }
#Preview("Page: Input 1") { PanePage(.input, page: 0) }
#Preview("Page: Input 2") { PanePage(.input, page: 1) }
#Preview("Page: Devices 1") { PanePage(.devices, page: 0) }
#Preview("Page: Devices 2") { PanePage(.devices, page: 1) }
#Preview("Page: Advanced 1") { PanePage(.advanced, page: 0) }
#Preview("Page: Advanced 2") { PanePage(.advanced, page: 1) }
#Preview("Page: Advanced 3") { PanePage(.advanced, page: 2) }
#Preview("Page: Advanced 4") { PanePage(.advanced, page: 3) }
#Preview("Page: Advanced 5") { PanePage(.advanced, page: 4) }
#Preview("Page: Advanced 6") { PanePage(.advanced, page: 5) }
#Preview("Page: Advanced 7") { PanePage(.advanced, page: 6) }

#endif
