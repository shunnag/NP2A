//
// QuickStartView.swift: an offline guide to the first boot and common controls.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

struct QuickStartView: View {
    let model: AppModel
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openSettings) private var openSettings

    var body: some View {
        ScrollView {
            content
        }
        .frame(minWidth: 430, minHeight: 340)
    }

    var content: some View {
        VStack(alignment: .leading, spacing: 20) {
            HStack(spacing: 14) {
                Image(nsImage: NSApp.applicationIconImage)
                    .resizable().frame(width: 64, height: 64)
                    .accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 4) {
                    Text("Starting your PC-98").font(.title.bold()).accessibilityAddTraits(.isHeader)
                    Text("PC-9821 is the default mode. Choose Machine > Machine Mode to switch to PC-9801.")
                        .foregroundStyle(.secondary)
                }
            }
            topic("Boot from a disk", symbol: "externaldrive") {
                Text("Put a bootable floppy in FDD1 or open a bootable hard disk image with ⌘O. Choose Machine > Reset… (⌥⌘R). New blank images contain no operating system.")
                Button("Open Disk Image…") {
                    dismiss()
                    model.mainWindow?.makeKeyAndOrderFront(nil)
                    model.openDiskImage()
                }
                .disabled(!model.session.isRunning || !model.machineTypeControlsEnabled)
            }
            if EmulatorCore.hasFeature(.rs, kind: .pc9821) {
                topic("PC-9821 CPUs and timing", symbol: "cpu") {
                    Text("For DOS and games, start with 1 CPU and Automatic. If the picture breaks up at high speed, lower the multiplier and reset. Test with a copy of your disk.")
                    Text("A new PC-9821 starts with 2 CPUs and 64 MB for Windows 2000. In Machine settings, choose Review 2-CPU Setup, then Restore Defaults to preview this configuration. Started CPUs shows how many the guest has brought online.")
                    Button("Machine Settings…") {
                        SettingsRouter.shared.selection = .machine
                        openSettings()
                    }
                }
            }
            topic("BIOS and fonts", symbol: "memorychip") {
                if EmulatorCore.hasFeature(.rs, kind: .pc9821) {
                    Text("Keep the built-in BIOS for multiple CPUs. For one CPU you can place bios.rom in the ROM folder and enable Use a BIOS ROM image in Advanced. You can use font.rom with either BIOS.")
                } else {
                    Text("You can start with the built-in BIOS and Mac fonts. To use your own bios.rom and font.rom, put them in the ROM folder and reopen the app.")
                }
                Button("Show ROM Folder in Finder") { model.showROMFolder() }
            }
            topic("Mouse and keyboard", symbol: "keyboard") {
                Text("Use the pointer button in the toolbar to choose whether a screen click captures the mouse. Press ⇧⌘M to capture or release it. Use Machine > Send Key for special keys. Pause and resume with ⌥⌘P.")
            }
            topic("Continue later", symbol: "clock.arrow.circlepath") {
                Text("Use Machine > Save State, or enable resume in Settings > General. States refer to disks by path. Keep the files in place and back them up separately.")
            }
            topic("MIDI music", symbol: "pianokeys") {
                Text("Download the standard SoundFont or choose your own .sf2 in Settings > Devices for MIDI playback. FM sound works without a SoundFont.")
            }
        }
        .fixedSize(horizontal: false, vertical: true)
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(24)
    }

    private func topic(_ title: LocalizedStringKey, symbol: String, @ViewBuilder body: () -> some View) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            Image(systemName: symbol)
                .font(.title3).foregroundStyle(.tint)
                .frame(width: 22).accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 6) {
                Text(title).font(.headline).accessibilityAddTraits(.isHeader)
                body()
            }
        }
    }
}
