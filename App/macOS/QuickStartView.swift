//
// QuickStartView.swift: an offline guide to the first boot and common controls.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import SwiftUI

struct QuickStartView: View {
    let model: AppModel
    @Environment(\.dismiss) private var dismiss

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
                    Text("NP2A starts in PC-9821 mode by default. Choose Machine > Machine Mode to switch to PC-9801.")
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
            topic("BIOS and fonts", symbol: "cpu") {
                Text("NP2A includes a BIOS and a 16-dot font. To use ROMs from your PC-98, put them in the ROM folder, choose which to use in Settings > General, then reset the machine.")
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
