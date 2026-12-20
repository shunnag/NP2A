//
// BoardOptionsTests.swift: the jumper and DIP switch encodings of the boards.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Testing
@testable import NP2Kit

struct BoardOptionsTests {
    /// PC-9801-26K and Speak Board jumpers: the Windows default 0xd1 is
    /// 0188h, INT5, ROM at CC000h; other bits stay as they are.
    @Test func jumpers26() {
        var j = Jumpers26(Jumpers26.windowsDefault)
        #expect(j.ioPort == 0x0188)
        #expect(j.interrupt == .int5)
        #expect(j.rom == .cc000)
        j.ioPort = 0x0088
        #expect(j.byte == 0xc1)
        j.interrupt = .int41
        #expect(j.byte == 0x81)
        j.interrupt = .int6
        #expect(j.byte == 0x41)
        j.rom = .notConnected
        #expect(j.byte == 0x44)
        j.rom = .d4000
        #expect(j.byte == 0x43)
        // Bits 3 and 5 are not jumpers here; they stay.
        var other = Jumpers26(0x28)
        other.interrupt = .int5
        other.rom = .d0000
        #expect(other.byte == 0xea)
        // 5, 6 and 7 read as no ROM, as Windows shows them.
        #expect(Jumpers26(0x07).rom == .notConnected)
        #expect(Jumpers26(0x05).rom == .notConnected)
    }

    /// PC-9801-86 switches: the Windows default 0x7f is 0188h, ROM on,
    /// INT5 enabled, sound ID 4x.
    @Test func switches86() {
        var s = Switches86(Switches86.windowsDefault)
        #expect(s.ioPort == 0x0188)
        #expect(s.hasROM)
        #expect(s.interrupt == .int5)
        #expect(s.interruptEnabled)
        #expect(s.soundID == 4)
        s.ioPort = 0x0288
        #expect(s.byte == 0x7e)
        s.hasROM = false
        #expect(s.byte == 0x7c)
        s.interrupt = .int41
        #expect(s.byte == 0x74)
        s.interruptEnabled = false
        #expect(s.byte == 0x64)
        s.soundID = 0
        #expect(s.byte == 0xe4)
        s.soundID = 7
        #expect(s.byte == 0x04)
        #expect(Switches86(0x08).interrupt == .int6)
    }

    @Test func speakBoardVR() {
        var vr = SpeakBoardVR(0)
        vr.left = true
        #expect(vr.byte == 1)
        vr.right = true
        #expect(vr.byte == 3)
        vr.left = false
        #expect(vr.byte == 2)
    }

    /// MPU-PC98II and S-MPU: 0x82 is E0D0h, INT2.
    @Test func mpuSwitches() {
        var m = MPUSwitches(MPUSwitches.windowsDefault)
        #expect(m.ioPort == 0xe0d0)
        #expect(m.interrupt == .int2)
        #expect(MPUSwitches.ioPorts.count == 16)
        #expect(MPUSwitches.ioPorts.first == 0xc0d0)
        #expect(MPUSwitches.ioPorts.last == 0xfcd0)
        m.ioPort = 0xc0d0
        #expect(m.byte == 0x02)
        m.ioPort = 0xfcd0
        #expect(m.byte == 0xf2)
        m.interrupt = .int5
        #expect(m.byte == 0xf3)
        for port in MPUSwitches.ioPorts {
            m.ioPort = port
            #expect(m.ioPort == port)
            #expect(m.interrupt == .int5)
        }
    }

    /// PC-9861K: the default {17h, 04h, 17h} is both channels synchronous at
    /// 9600 bps, CH.1 INT0 and CH.2 INT5.
    @Test func pc9861kSwitches() {
        var s = PC9861KSwitches(PC9861KSwitches.windowsDefault)
        for channel in [1, 2] {
            #expect(s.mode(channel: channel) == .synchronous)
            #expect(PC9861KSwitches.speeds[s.speedIndex(channel: channel)] == 9600)
        }
        #expect(s.channel1Interrupt == .int0)
        #expect(s.channel2Interrupt == .int5)

        // Each mode and speed survives a round trip, but the lowest speed,
        // which asynchronous modes cannot have (it comes out as 150 bps).
        for mode in PC9861KSwitches.Mode.allCases {
            for index in PC9861KSwitches.speeds.indices {
                s.set(channel: 2, speedIndex: index, mode: mode)
                #expect(s.mode(channel: 2) == mode)
                let expected = (index == 0 && mode.rawValue & 0x02 == 0) ? 1 : index
                #expect(s.speedIndex(channel: 2) == expected, "\(mode) \(index)")
                #expect(s.bytes[0] == 0x17, "channel 1 untouched")
            }
        }
        // GetMode's encoding: synchronous 9600 is 17h, asynchronous 19200 20h.
        s.set(channel: 1, speedIndex: 7, mode: .synchronous)
        #expect(s.bytes[0] == 0x17)
        s.set(channel: 1, speedIndex: 8, mode: .asynchronous)
        #expect(s.bytes[0] == 0x20)
        // The core reads 20h as 19200 bps (pc9861k_getspeed); Windows'
        // dialog (SetMode, which tests the whole byte instead of bit 1) would
        // show 1200 bps. This follows the core.
        #expect(PC9861KSwitches.speeds[PC9861KSwitches([0x20, 0, 0]).speedIndex(channel: 1)] == 19200)

        s.channel1Interrupt = .int2
        #expect(s.bytes[1] == 0x05)
        s.channel2Interrupt = .int6
        #expect(s.bytes[1] == 0x0d)
        s.channel1Interrupt = .int1
        #expect(s.bytes[1] == 0x0e)
    }

    /// The sections each sound board reads, and their keys, in either
    /// machine type.
    @Test(arguments: CoreKind.allCases) func boardSections(kind: CoreKind) {
        let catalog = CoreCatalog(kind)
        for board in SoundBoard.all {
            for section in BoardSection.sections(forBoard: board.id) {
                #expect(!section.keys.isEmpty || !catalog.hasFeature(.soundBlaster16), "\(board.name) \(section)")
            }
        }
        #expect(BoardSection.sections(forBoard: 0x46) == [.pc9801_86, .pc9801_118, .soundBlaster16])
        #expect(BoardSection.sections(forBoard: 0x00).isEmpty)
        #expect(BoardSection.sections(forBoard: 0x80).isEmpty)
        // Every key a section names exists, and every section key belongs to
        // the Sound pane.
        for section in BoardSection.allCases {
            for key in section.keys {
                #expect(catalog.availability(of: key) == .live, "\(key)")
                #expect(SettingsPane.owner(of: key) == .sound, "\(key)")
            }
        }
        // The choices are values the core takes.
        let dma = catalog.info("opt118dm")?.choices.map { Int($0) }
        #expect(dma == BoardChoices.dma118)
    }

    @Test(arguments: CoreKind.allCases) func activeSoundBoardDefaults(kind: CoreKind) {
        let defaults = MachineSettings(kind: kind)
        var settings = defaults
        settings[number: "optSPBRD"] = 0x28
        settings[bool: "optSPB_X"] = !defaults[bool: "optSPB_X"]
        settings[number: "optSPBVR"] = 3
        settings[number: "optSPBVL"] = 24
        let ports = [0x088, 0x188, 0x488, 0x588]
        #expect(BoardSection.fixedOPNPorts(forBoard: 0x30) == ports)
        #expect(BoardSection.fixedOPNPorts(forBoard: 0x50) == (ports + [0x288]).sorted())
        for id: UInt8 in [0x20, 0x24, 0x40, 0x30, 0x50] {
            let px = id == 0x30 || id == 0x50
            settings.soundBoardID = id
            for fmgen in defaults.useFMGen == nil ? [false] : [false, true] {
                if defaults.useFMGen != nil { settings.useFMGen = fmgen }
                let result = BoardSection.restoringDefaults(forBoard: id, in: settings)
                let jumper = defaults[number: "optSPBRD"]
                #expect(result[number: "optSPBRD"] == (px ? (jumper & 0xc7) | 0x28 : jumper))
                #expect(result[bool: "optSPB_X"] == (px ? settings : defaults)[bool: "optSPB_X"])
                for key in ["optSPBVR", "optSPBVL"] {
                    #expect(result[number: key] == (fmgen ? settings : defaults)[number: key])
                }
                #expect(BoardSection.restoringDefaults(forBoard: id, in: result) == result)
            }
        }
    }

    /// The core's defaults against the Defaults buttons of NP2kai for
    /// Windows' option pages. Restore Board Defaults restores the core's.
    @Test(arguments: CoreKind.allCases) func defaultsMatchWindows(kind: CoreKind) {
        let catalog = CoreCatalog(kind)
        var differences: [String] = []
        for section in BoardSection.allCases {
            for (key, windows) in section.windowsDefaults where catalog.has(key) {
                let core = catalog.defaultValue(key) ?? "?"
                if SettingValue.normalized(windows, for: key) != core {
                    differences.append("\(key): core \(core), Windows \(windows)")
                }
            }
        }
        for key in ["optMPU98", "opt_SMPU"] {
            let core = catalog.defaultValue(key) ?? "?"
            if core != "82" { differences.append("\(key): core \(core), Windows 82") }
        }
        let pc9861 = catalog.defaultValue("pc9861_s") ?? "?"
        if pc9861 != "17 04 17" { differences.append("pc9861_s: core \(pc9861)") }
        #expect(differences == BoardOptionsTests.knownDifferences, "\(differences)")
    }

    static let knownDifferences: [String] = []

    /// F12 and Page Up/Down (KeyMapping), and the keys of the wheel actions.
    @Test func f12AndPageKeys() {
        let usage = HIDUsage.f12
        #expect(KeyMapping(layout: .jis).pc98Code(forHIDUsage: usage) == PC98Key.vf2)
        #expect(KeyMapping(layout: .jis, f12: .copy).pc98Code(forHIDUsage: usage) == 0x61)
        #expect(KeyMapping(layout: .jis, f12: .stop).pc98Code(forHIDUsage: usage) == 0x60)
        #expect(KeyMapping(layout: .jis, f12: .keypadEquals).pc98Code(forHIDUsage: usage) == 0x4d)
        #expect(KeyMapping(layout: .jis, f12: .keypadComma).pc98Code(forHIDUsage: usage) == 0x4f)
        #expect(KeyMapping(layout: .jis, f12: .userKey1).pc98Code(forHIDUsage: usage) == 0x76)
        #expect(KeyMapping(layout: .jis, f12: .userKey2).pc98Code(forHIDUsage: usage) == 0x77)
        #expect(KeyMapping(layout: .jis, f12: .mouseCapture).pc98Code(forHIDUsage: usage) == nil)
        #expect(F12Key.allCases.allSatisfy { $0.isAvailable })
        // No Wait while F12 is held, or switched at each press.
        #expect(F12Key.noWait.noWaitChange(pressed: true) == .on)
        #expect(F12Key.noWait.noWaitChange(pressed: false) == .off)
        #expect(F12Key.noWaitToggle.noWaitChange(pressed: true) == .toggle)
        #expect(F12Key.noWaitToggle.noWaitChange(pressed: false) == nil)
        #expect(F12Key.vf2.noWaitChange(pressed: true) == nil)
        #expect(F12Key.noWait.pc98Code == nil && F12Key.mouseCapture.pc98Code == nil)

        #expect(KeyMapping(layout: .ansi).pc98Code(forHIDUsage: HIDUsage.pageUp) == PC98Key.rollUp)
        let swapped = KeyMapping(layout: .ansi, swapsPageKeys: true)
        #expect(swapped.pc98Code(forHIDUsage: HIDUsage.pageUp) == PC98Key.rollDown)
        #expect(swapped.pc98Code(forHIDUsage: HIDUsage.pageDown) == PC98Key.rollUp)

        #expect(InputController.wheelKeys(.cursorKeys, steps: 2) == [0x3a, 0x3a])
        #expect(InputController.wheelKeys(.cursorKeys, steps: -1) == [0x3d])
        #expect(InputController.wheelKeys(.rollKeys, steps: 1) == [0x37])
        #expect(InputController.wheelKeys(.rollKeys, steps: -3) == [0x36, 0x36, 0x36])
        #expect(InputController.wheelKeys(.rollKeys, steps: -30).count == 8)
        #expect(InputController.wheelKeys(.volume, steps: 1).isEmpty)
        #expect(InputController.wheelKeys(.none, steps: 1).isEmpty)
    }

    // MARK: Resources

    @Test func boardResourceNotes() {
        let shared = { (resource: BoardResource, boards: [ExpansionBoard]) in
            BoardResourceNote(kind: .shared, resource: resource, boards: boards)
        }
        let moved = { (resource: BoardResource, to: BoardResource, boards: [ExpansionBoard]) in
            BoardResourceNote(kind: .moved(to: to), resource: resource, boards: boards)
        }
        // NP2kai for Windows' Defaults of the 86, 118 and SB16 pages.
        var values = ["opt86BRD": "7f", "opt118io": "0188", "opt118dm": "3", "opt118if": "12", "opt118ip": "12",
                      "optsb16d": "3", "optsb16i": "5", "optSPBRD": "d1", "opt26BRD": "d1",
                      "optwssdm": "1", "optwssip": "3"]
        // One board: nothing to say.
        values["SNDboard"] = "04"
        #expect(BoardResources.notes(values).isEmpty)
        // 118 + SB16: both DMA 3; upstream does not move either.
        values["SNDboard"] = "45"
        #expect(BoardResources.notes(values) == [shared(.dma(3), [.pc9801_118, .soundBlaster16])])
        values["optsb16d"] = "0"
        #expect(BoardResources.notes(values).isEmpty)
        values["optsb16d"] = "3"
        // 86 + 118: the core moves the 118's FM sound to 0288h and its
        // interrupt to INT0 (board118_reset, cs4231io_reset).
        values["SNDboard"] = "68"
        #expect(BoardResources.notes(values) == [moved(.ioPort(0x188), .ioPort(0x288), [.pc9801_118, .pc9801_86]),
                                                 moved(.interrupt(12), .interrupt(3), [.pc9801_118, .pc9801_86])])
        // ... and with the SB16 also the DMA channel, which nobody moves.
        values["SNDboard"] = "46"
        #expect(BoardResources.notes(values).contains(shared(.dma(3), [.pc9801_118, .soundBlaster16])))
        // The 86 at INT0: the 118 gets INT5.
        values["SNDboard"] = "68"
        values["opt86BRD"] = "73"
        #expect(BoardResources.notes(values).contains(moved(.interrupt(12), .interrupt(12), [.pc9801_118, .pc9801_86])) == false)
        values["opt118ip"] = "3"
        #expect(BoardResources.notes(values).contains(moved(.interrupt(3), .interrupt(12), [.pc9801_118, .pc9801_86])))
        values["opt86BRD"] = "7f"
        values["opt118ip"] = "12"
        // 86 + Speak Board: both 0188h and INT5 by default, unresolved.
        values["SNDboard"] = "24"
        #expect(BoardResources.notes(values) == [shared(.ioPort(0x188), [.pc9801_86, .speakBoard]),
                                                 shared(.interrupt(12), [.pc9801_86, .speakBoard])])
        // 86 + 26K: fixed ports; the 26K's INT5 moves to INT41.
        values["SNDboard"] = "06"
        #expect(BoardResources.notes(values) == [moved(.interrupt(12), .interrupt(10), [.pc9801_26K, .pc9801_86])])
        // ... unless the 86 raises no interrupt.
        values["opt86BRD"] = "6f"
        #expect(BoardResources.notes(values).isEmpty)
        values["opt86BRD"] = "7f"
        // MIDI boards: both at E0D0h and INT2 when both are on.
        values["SNDboard"] = "04"
        values["optMPU98"] = "82"
        values["opt_SMPU"] = "82"
        values["USEMPU98"] = "true"
        values["USE_SMPU"] = "false"
        #expect(BoardResources.notes(values).isEmpty)
        values["USE_SMPU"] = "true"
        #expect(BoardResources.notes(values) == [shared(.ioPort(0xe0d0), [.mpuPC98II, .sMPU]),
                                                 shared(.interrupt(6), [.mpuPC98II, .sMPU])])
        // An MPU at INT5 meets the 86's INT5.
        values["USE_SMPU"] = "false"
        values["optMPU98"] = "83"
        #expect(BoardResources.notes(values) == [shared(.interrupt(12), [.pc9801_86, .mpuPC98II])])
    }

    /// The core's own defaults: 118 + SB16 share DMA 3 (when this build has
    /// the SB16).
    @Test(arguments: CoreKind.allCases) func defaultBoardResources(kind: CoreKind) {
        var values = MachineSettings(kind: kind).values
        values["SNDboard"] = "45"
        let notes = BoardResources.notes(values)
        if values["optsb16d"] != nil {
            #expect(notes.contains(BoardResourceNote(kind: .shared, resource: .dma(3),
                                                     boards: [.pc9801_118, .soundBlaster16])))
        }
        values["SNDboard"] = "68"
        #expect(BoardResources.notes(values).allSatisfy {
            if case .moved = $0.kind { true } else { false }
        })
    }
}
