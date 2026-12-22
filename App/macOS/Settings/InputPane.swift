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
    @State private var showButtonMapping = false

    var body: some View {
        @Bindable var preferences = model.preferences
        Form {
            Section("Keyboard", scope: .shared) {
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
            }
            .settingsHelp(Text("Option is GRPH. F11–F15 are vf1–vf5. Use Machine > Send Key for keys your keyboard lacks."))
            Section("Mouse", scope: .shared) {
                LabeledContent("Speed") {
                    Slider(value: $preferences.mouseSpeed, in: 0.25...4)
                }
                Toggle("Click the screen to capture the mouse", isOn: Bindable(model).clickToCapture)
                    .settingsHelp(Text("The pointer button in the toolbar changes this setting. Press ⇧⌘M to capture or release the mouse at any time."))
                Toggle("Seamless mouse when capture is off", isOn: Bindable(model).seamlessMouse)
                    .settingsHelp(Text("Requires the NP21/W mouse driver in the guest. Enabling this turns off click capture. Use the toolbar pointer button to switch back."))
                Picker("Scroll wheel", selection: $preferences.wheelAction) {
                    wheelChoices
                }
                .settingsHelp(wheelHelp)
                Picker("Scroll wheel with Control or Shift", selection: $preferences.modifiedWheelAction) {
                    wheelChoices
                }
                .settingsHelp(wheelHelp)
            }
            Section("Game controller", scope: .shared) {
                Picker("Controller", selection: $preferences.gamepadMode) {
                    Text("Off").tag(GamepadMode.off)
                    Text("Joystick port").tag(GamepadMode.joystick)
                    Text("Keyboard keys").tag(GamepadMode.keys)
                }
                LabeledContent("Connected") {
                    Text(model.gamepad.controllerName ?? String(localized: "None"))
                }
                Button("Button Mapping…") { showButtonMapping = true }
                    .unavailableRow(preferences.gamepadMode == .off,
                                    help: Text("Set “\(String(localized: "Controller"))” to something other than “\(String(localized: "Off"))” to change this."))
            }
            Section("PC-98 keyboard", scope: .machine(editor.kind)) {
                if editor.catalog.has("rs_clip") {
                    Toggle("Exchange text with Windows 2000 (NPCLIP)", isOn: editor.bool("rs_clip"))
                        .settingsHelp(Text("Install and run NPCLIP in Windows. Use the Edit menu to send or receive text. NP2A never syncs the Mac clipboard automatically."))
                }
                Toggle("SHIFT locks when pressed", isOn: editor.bit("XSHIFT", 1))
                    .settingsHelp(Text("The right Shift key only, as on NP2kai for Windows."))
                Toggle("CTRL locks when pressed", isOn: editor.bit("XSHIFT", 2))
                Toggle("GRPH locks when pressed", isOn: editor.bit("XSHIFT", 4))
                Picker("Keys as a joystick", selection: editor.number("KEY_MODE")) {
                    Text("Off").tag(0)
                    Text("Joystick 1").tag(1)
                    Text("Joystick 2").tag(2)
                }
                .settingsHelp(Text("As a joystick, the arrow keys and keypad 8, 4, 6 and 2 move the stick; Z and Return are button 1, X and Space button 2. Also in the Machine menu."))
            }
            .disabled(!editor.isLoaded)
            Section("PC-98 mouse", scope: .machine(editor.kind)) {
                Toggle("Limit the mouse's top speed", isOn: editor.bool("SLOWMOUS"))
                Toggle("Rapid fire for the mouse buttons", isOn: editor.bool("MS_RAPID"))
            }
            .disabled(!editor.isLoaded)
            Section("Joystick", scope: .machine(editor.kind)) {
                if editor.catalog.has("rs_joy") {
                    Toggle("Virtual joystick for Windows 2000 (NPJOY)", isOn: editor.bool("rs_joy"))
                        .settingsHelp(Text("Choose Joystick port above and run NPJINST.EXE in Windows. The left stick and A, B, X, Y work independently of sound board mappings."))
                }
                Toggle("Swap the joystick buttons", isOn: editor.bool("btn_MODE"))
                Toggle("Rapid fire for the joystick buttons", isOn: editor.bool("btnRAPID"))
                if editor.catalog.availability(of: "GAMEPORT") == .live {
                    Toggle("Sound board game port", isOn: $editor.settings.gamePort)
                        .settingsHelp(Text("Game port of the sound board (Sound Blaster 16, PC-9801-118)"))
                    Toggle("Analog stick", isOn: editor.bool("ANLG_JOY"))
                        .dependentRow(on: "Sound board game port", isOn: editor.settings.gamePort)
                } else {
                    LockedSetting("Sound board game port", mode: .pc9821)
                    LockedSetting("Analog stick", mode: .pc9821)
                }
            }
            .disabled(!editor.isLoaded)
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
        .onChange(of: preferences.wheelAction) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.modifiedWheelAction) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.gamepadMode) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.gamepadButtons) { _, _ in model.applyPreferences() }
        .onChange(of: preferences.gamepadDPad) { _, _ in model.applyPreferences() }
        .sheet(isPresented: $showButtonMapping) {
            GamepadMappingSheet(preferences: model.preferences, editor: editor)
        }
    }

    @ViewBuilder
    private var wheelChoices: some View {
        Text("Nothing").tag(WheelAction.none)
        if editor.catalog.hasFeature(.rs) || model.preferences.wheelAction == .seamlessWheel ||
            model.preferences.modifiedWheelAction == .seamlessWheel {
            Text("Windows 2000 wheel (RSMOUSE)").tag(WheelAction.seamlessWheel)
                .disabled(!editor.catalog.hasFeature(.rs))
        }
        Text("Volume").tag(WheelAction.volume)
        Text("Mouse speed").tag(WheelAction.mouseSpeed)
        Text("Up and down arrow keys").tag(WheelAction.cursorKeys)
        Text("ROLL UP and ROLL DOWN").tag(WheelAction.rollKeys)
    }

    private var wheelHelp: Text {
        if editor.catalog.hasFeature(.rs) {
            return Text("Windows 2000 scrolling requires RSMOUSE and seamless mouse mode. Release capture to scroll.")
        }
        return Text("Choose what the wheel does over the guest screen.")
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

/// What the game controller's buttons press on the PC-98 joystick (NP2kai
/// for Windows: the Joypad page's Trigger 1, Trigger 2 and Rapid fire boxes
/// for buttons A to D, and POV -> X-Y axes).
struct GamepadMappingSheet: View {
    @Bindable var preferences: AppPreferences
    let editor: MachineSettingsEditor

    private static let keys: [AppPreferences.Key] = [.gamepadButtons, .gamepadDPad]

    var body: some View {
        SettingsSheet(title: "Button Mapping", restoreTitle: "Restore Mapping Defaults", keys: [], editor: editor,
                      preferences: (restore: { preferences.restoreDefaults(Self.keys) },
                                    isAtDefaults: preferences.isAtDefaults(Self.keys))) {
            Section {
                Grid(alignment: .leading, horizontalSpacing: 24, verticalSpacing: 10) {
                    GridRow {
                        Text("Button")
                        Text("Trigger 1")
                        Text("Trigger 2")
                        Text("Rapid fire")
                    }
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    ForEach(GamepadButtonMapping.Button.allCases, id: \.self) { button in
                        GridRow {
                            // VoiceOver: the button, then what it does; each
                            // checkbox after it is named by its column alone.
                            Text(verbatim: Self.name(button))
                                .accessibilityLabel(Text(verbatim: Self.name(button)))
                                .accessibilityValue(Text(assigned(button)))
                            box(button, .trigger1, "Trigger 1")
                            box(button, .trigger2, "Trigger 2")
                            box(button, .rapidFire, "Rapid fire")
                        }
                    }
                }
            } footer: {
                Text("Rapid fire makes the button's triggers fire repeatedly while it is held. The mapping applies when the controller drives the joystick port.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            Section {
                Toggle("Move with the D-pad too", isOn: $preferences.gamepadDPad)
            } footer: {
                Text("The left stick always moves the joystick.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }

    /// The face button's name as on the controller.
    private static func name(_ button: GamepadButtonMapping.Button) -> String {
        switch button {
        case .a: "A"
        case .b: "B"
        case .x: "X"
        case .y: "Y"
        }
    }

    private func box(_ button: GamepadButtonMapping.Button, _ action: GamepadButtonMapping.Action,
                     _ title: LocalizedStringKey) -> some View {
        Toggle(title, isOn: Binding(
            get: { preferences.gamepadButtons[button].contains(action) },
            set: { on in
                var mapping = preferences.gamepadButtons
                if on { mapping[button].insert(action) } else { mapping[button].remove(action) }
                preferences.gamepadButtons = mapping
            }))
            .toggleStyle(.checkbox)
            .labelsHidden()
    }

    /// What a button does, for VoiceOver ("Trigger 1, Rapid fire", or
    /// "None").
    private func assigned(_ button: GamepadButtonMapping.Button) -> String {
        let actions = preferences.gamepadButtons[button]
        let names = [(GamepadButtonMapping.Action.trigger1, String(localized: "Trigger 1")),
                     (.trigger2, String(localized: "Trigger 2")),
                     (.rapidFire, String(localized: "Rapid fire"))]
            .filter { actions.contains($0.0) }.map(\.1)
        return names.isEmpty ? String(localized: "None") : names.formatted(.list(type: .and, width: .narrow))
    }
}
