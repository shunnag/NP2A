//
// MainToolbar.swift: the main window's toolbar.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

struct MainToolbar: CustomizableToolbarContent {
    let model: AppModel

    var body: some CustomizableToolbarContent {
        ToolbarItem(id: "run", placement: .navigation) {
            Button {
                model.togglePause()
            } label: {
                if model.isPaused {
                    Label("Run", systemImage: "play.fill")
                } else {
                    Label("Pause", systemImage: "pause.fill")
                }
            }
            .help(model.isPaused ? "Resume the machine" : "Pause the machine")
            .disabled(!model.session.isRunning)
        }
        ToolbarItem(id: "reset", placement: .navigation) {
            Button {
                model.requestReset()
            } label: {
                Label("Reset", systemImage: "arrow.counterclockwise")
            }
            .help("Reset the machine")
            .disabled(!model.session.isRunning)
        }
        ToolbarItem(id: "fdd1") {
            DriveToolbarItem(model: model, drive: 0)
        }
        ToolbarItem(id: "fdd2") {
            DriveToolbarItem(model: model, drive: 1)
        }
        ToolbarItem(id: "disks") {
            DiskActivityView(model: model)
        }
        .defaultCustomization(.visible)
        ToolbarItem(id: "speed") {
            SpeedView(model: model)
        }
        ToolbarItem(id: "volume") {
            VolumeControl(preferences: model.preferences, model: model)
        }
        ToolbarItem(id: "mouse") {
            Toggle(isOn: Binding(get: { model.input.isMouseCaptured },
                                 set: { model.input.setMouseCaptured($0) })) {
                Label("Capture Mouse", systemImage: "computermouse")
            }
            .help("Capture the mouse for the PC-98 (⇧⌘M)")
            .disabled(!model.isRunning)
        }
        .defaultCustomization(.hidden)
    }
}

/// A floppy drive: name, access lamp and a menu.
struct DriveToolbarItem: View {
    let model: AppModel
    let drive: Int
    @State private var isTargeted = false

    var body: some View {
        let state = model.session.floppies[drive]
        let busy = model.session.driveStatus.floppyAccess(drive)
        Menu {
            DriveMenuContent(model: model, drive: drive)
        } label: {
            HStack(spacing: 6) {
                Image(systemName: state.isEmpty ? "opticaldiscdrive" : "opticaldiscdrive.fill")
                    .symbolRenderingMode(.hierarchical)
                Circle()
                    .fill(busy ? Color.green : Color.secondary.opacity(0.3))
                    .frame(width: 6, height: 6)
                    .accessibilityHidden(true)
                Text(state.url?.lastPathComponent ?? String(localized: "FDD\(drive + 1)"))
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .frame(maxWidth: 140, alignment: .leading)
            }
        }
        .menuIndicator(.visible)
        .help(state.url?.lastPathComponent ?? String(localized: "Drive \(drive + 1) is empty"))
        .accessibilityLabel(Text("Floppy drive \(drive + 1)"))
        .accessibilityValue(Text(state.url?.lastPathComponent ?? String(localized: "Empty")))
        .dropDestination(for: URL.self) { urls, _ in
            guard let url = urls.first else { return false }
            model.insertFloppy(url, drive: drive)
            return true
        } isTargeted: { isTargeted = $0 }
        .background(isTargeted ? Color.accentColor.opacity(0.25) : .clear, in: RoundedRectangle(cornerRadius: 6))
    }
}

/// Insert, recent images, eject and write protection of one drive.
struct DriveMenuContent: View {
    let model: AppModel
    let drive: Int

    var body: some View {
        let state = model.session.floppies[drive]
        Button("Insert Disk…") { model.chooseFloppy(drive: drive) }
        Menu("Insert Recent") {
            let recents = model.bookmarks.recents(of: .floppy)
            ForEach(recents) { bookmark in
                Button(bookmark.name) { model.insertRecent(bookmark, drive: drive) }
            }
            if recents.isEmpty {
                Text("No Recent Disks")
            }
        }
        Divider()
        Button("Eject") { model.ejectFloppy(drive) }
            .disabled(state.isEmpty)
        Toggle("Write Protect", isOn: Binding(get: { state.isReadOnly },
                                              set: { _ in model.toggleWriteProtect(drive) }))
            .disabled(state.isEmpty || !state.isReady)
    }
}

/// Hard disk and CD-ROM access lamps.
struct DiskActivityView: View {
    let model: AppModel

    var body: some View {
        let status = model.session.driveStatus
        HStack(spacing: 8) {
            Label {
                Text("HDD")
            } icon: {
                Image(systemName: "internaldrive")
                    .foregroundStyle(status.hardDiskAccess ? Color.orange : Color.secondary)
            }
            .help("Hard disk activity")
            if model.session.cdDrive != nil {
                Menu {
                    Button("Insert CD-ROM…") { model.chooseCD() }
                    Button("Eject CD-ROM") { model.insertCD(nil) }
                        .disabled(model.session.cdPath == nil)
                } label: {
                    Image(systemName: model.session.cdPath == nil ? "opticaldisc" : "opticaldisc.fill")
                        .foregroundStyle(status.cdAccess ? Color.orange : Color.secondary)
                }
                .help(model.session.cdPath.map { URL(fileURLWithPath: $0).lastPathComponent } ?? String(localized: "CD-ROM drive"))
                .accessibilityLabel("CD-ROM drive")
            }
        }
        .labelStyle(.iconOnly)
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Disk activity")
    }
}

struct SpeedView: View {
    let model: AppModel

    var body: some View {
        let percent = Int((model.session.speed * 100).rounded())
        let fps = model.session.framesPerSecond
        VStack(alignment: .trailing, spacing: 0) {
            Text("\(percent)%")
                .font(.callout.monospacedDigit())
            Text(fps.formatted(.number.precision(.fractionLength(1))) + " fps")
                .font(.caption2.monospacedDigit())
                .foregroundStyle(.secondary)
        }
        .frame(minWidth: 56, alignment: .trailing)
        .help("Emulation speed and frame rate")
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Speed")
        .accessibilityValue(Text("\(percent) percent"))
    }
}

struct VolumeControl: View {
    @Bindable var preferences: AppPreferences
    let model: AppModel
    @State private var showSlider = false

    var body: some View {
        Button {
            showSlider.toggle()
        } label: {
            Label("Volume", systemImage: preferences.isMuted ? "speaker.slash.fill" : "speaker.wave.2.fill")
        }
        .help("Volume")
        .popover(isPresented: $showSlider, arrowEdge: .bottom) {
            HStack {
                Toggle("Mute", isOn: $preferences.isMuted)
                    .toggleStyle(.button)
                Slider(value: $preferences.volume, in: 0...1) {
                    Text("Volume")
                }
                .frame(width: 160)
            }
            .padding()
            .onChange(of: preferences.volume) { _, _ in model.applyPreferences() }
            .onChange(of: preferences.isMuted) { _, _ in model.applyPreferences() }
        }
    }
}
