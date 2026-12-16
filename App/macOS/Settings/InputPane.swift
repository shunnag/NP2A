//
// InputPane.swift: the Input pane of the Settings window.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// Keyboard, mouse and game controller (NP2kai for Windows: Device >
/// Keyboard, Device > Mouse, the F12 and wheel menus, Other > Joy reverse,
/// Joy rapid and Mouse rapid, the Joypad page).
struct InputPane: View {
    let model: AppModel
    @Bindable var editor: MachineSettingsEditor

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Keyboard") {
                Picker("Keyboard layout", selection: $preferences.keyboardLayout) {
                    Text("Automatic (\(layoutName(MacKeyboardLayout.current())))").tag(LayoutPreference.automatic)
                    Text("Japanese (JIS)").tag(LayoutPreference.jis)
                    Text("US (ANSI)").tag(LayoutPreference.ansi)
                    Text("International (ISO)").tag(LayoutPreference.iso)
                }
                Picker("NFER and XFER keys", selection: $preferences.conversionKeys) {
                    Text("英数 and かな only").tag(ConversionKeyMapping.none)
                    Text("Left and right Command").tag(ConversionKeyMapping.commandKeys)
                }
                Picker("F12 key", selection: $preferences.f12Key) {
                    ForEach(F12Key.allCases) { key in
                        Text(f12Name(key)).tag(key)
                    }
                }
                Toggle("Page Up is ROLL DOWN, Page Down is ROLL UP", isOn: $preferences.swapPageKeys)
                Text("Option is GRPH. F11–F15 are vf1–vf5. Use Machine > Send Key for keys your keyboard lacks.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section {
                Toggle("SHIFT locks when pressed", isOn: editor.bit("XSHIFT", 1))
                Toggle("CTRL locks when pressed", isOn: editor.bit("XSHIFT", 2))
                Toggle("GRPH locks when pressed", isOn: editor.bit("XSHIFT", 4))
                Picker("Keys as a joystick", selection: editor.number("KEY_MODE")) {
                    Text("Off").tag(0)
                    Text("Joystick 1").tag(1)
                    Text("Joystick 2").tag(2)
                }
            } header: {
                Text("PC-98 keyboard")
            } footer: {
                Text("As a joystick, the arrow keys and keypad 8, 4, 6 and 2 move the stick; Z and Return are button 1, X and Space button 2. Also in the Machine menu.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            .disabled(!editor.isLoaded)
            Section("Mouse") {
                LabeledContent("Speed") {
                    Slider(value: $preferences.mouseSpeed, in: 0.25...4)
                }
                Toggle("Click the screen to capture the mouse", isOn: $preferences.clickToCapture)
                Toggle("Limit the mouse's top speed", isOn: editor.bool("SLOWMOUS"))
                    .disabled(!editor.isLoaded)
                Toggle("Rapid fire for the mouse buttons", isOn: editor.bool("MS_RAPID"))
                    .disabled(!editor.isLoaded)
                Picker("Scroll wheel", selection: $preferences.wheelAction) {
                    wheelChoices
                }
                Picker("Scroll wheel with Control or Shift", selection: $preferences.modifiedWheelAction) {
                    wheelChoices
                }
            }
            Section {
                Toggle("Move the PC-98 pointer without capturing the mouse", isOn: .constant(false))
                    .disabled(true)
                UnsupportedNote()
            }
            Section("Game controller") {
                Picker("Controller", selection: $preferences.gamepadMode) {
                    Text("Off").tag(GamepadMode.off)
                    Text("Joystick port").tag(GamepadMode.joystick)
                    Text("Keyboard keys").tag(GamepadMode.keys)
                }
                LabeledContent("Connected") {
                    Text(model.gamepad.controllerName ?? String(localized: "None"))
                }
                Group {
                    Toggle("Swap the joystick buttons", isOn: editor.bool("btn_MODE"))
                    Toggle("Rapid fire for the joystick buttons", isOn: editor.bool("btnRAPID"))
                    Toggle("Game port of the sound board (Sound Blaster 16, PC-9801-118)", isOn: $editor.settings.gamePort)
                    Toggle("Analog stick", isOn: editor.bool("ANLG_JOY"))
                        .disabled(!editor.settings.gamePort)
                }
                .disabled(!editor.isLoaded)
            }
            Section {
                Button("Button Mapping…") {}
                    .disabled(true)
                UnsupportedNote()
            }
        }
        .formStyle(.grouped)
        .safeAreaBar(edge: .bottom) {
            SettingsPaneFooter(pane: .input, model: model, editor: editor)
        }
        .modifier(SettingsPaneHeight())
        .onChange(of: preferences.keyboardLayout) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.conversionKeys) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.f12Key) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.swapPageKeys) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.mouseSpeed) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.clickToCapture) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.wheelAction) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.modifiedWheelAction) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.gamepadMode) { _, _ in model.applyPreferences() }
    }

    @ViewBuilder
    private var wheelChoices: some View {
        Text("Nothing").tag(WheelAction.none)
        Text("Volume").tag(WheelAction.volume)
        Text("Mouse speed").tag(WheelAction.mouseSpeed)
        Text("Up and down arrow keys").tag(WheelAction.cursorKeys)
        Text("ROLL UP and ROLL DOWN").tag(WheelAction.rollKeys)
    }

    private func f12Name(_ key: F12Key) -> String {
        switch key {
        case .vf2: String(localized: "vf2")
        case .mouseCapture: String(localized: "Capture or release the mouse")
        case .copy: String(localized: "COPY")
        case .stop: String(localized: "STOP")
        case .keypadEquals: String(localized: "Keypad =")
        case .keypadComma: String(localized: "Keypad ,")
        case .userKey1: String(localized: "User key 1")
        case .userKey2: String(localized: "User key 2")
        case .noWait: String(localized: "No Wait while held")
        case .noWaitToggle: String(localized: "Turn No Wait on or off")
        }
    }

    private func layoutName(_ layout: KeyboardLayoutType) -> String {
        switch layout {
        case .jis: String(localized: "JIS")
        case .ansi: String(localized: "ANSI")
        case .iso: String(localized: "ISO")
        }
    }
}
