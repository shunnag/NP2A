//
// BoardOptions.swift: jumpers, DIP switches and options of the boards.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//
// The encodings are those of NP2kai for Windows' option dialogs, transcribed
// from windows/dialog/d_sound.cpp (s_io26, s_int26, s_rom26, s_io86, s_int86,
// s_id86, s_io118, s_id118, s_dma118, s_int118f, s_int118p, s_int118m,
// s_iowavestar, s_dmawavestar, s_irqwavestar, s_iosb16, s_dmasb16, s_intsb16
// and the Defaults buttons), windows/dialog/d_mpu98.cpp (the I/O port list
// and s_int) and windows/dialog/d_serial.cpp (s_int1, s_int2, s_sync,
// GetMode), which upstream's LICENSES/LICENSE.TXT covers (quoted in
// THIRD-PARTY-NOTICES.md). The core reads them in cbus/board26k.c,
// board86.c, boardspb.c, board118.c, cs4231io.c, boardsb16.c, boardws.c,
// mpu98ii.c, smpu98.c and pc9861k.c.
//

/// The I/O port, interrupt and ROM jumpers of the PC-9801-26K (opt26BRD),
/// which the 26K-compatible boards (Sound Orchestra, Little Orchestra L,
/// Multimedia Orchestra) read too, and of the Speak Board, Spark Board and
/// Otomi boards (optSPBRD): d_sound.cpp s_io26, s_int26, s_rom26.
public struct Jumpers26: Equatable, Sendable {
    public var byte: UInt8

    public init(_ byte: UInt8) { self.byte = byte }

    /// The Defaults button of the 26 and SPB pages (IDC_SND26DEF, IDC_SPBDEF).
    public static let windowsDefault: UInt8 = 0xd1

    public enum Interrupt: UInt8, CaseIterable, Sendable {
        case int0 = 0x00, int41 = 0x80, int5 = 0xc0, int6 = 0x40
    }

    public enum ROM: UInt8, CaseIterable, Sendable {
        case c8000 = 0, cc000 = 1, d0000 = 2, d4000 = 3, notConnected = 4
    }

    public static let ioPorts: [UInt16] = [0x0088, 0x0188]

    /// Bit 4: 0088h when clear, 0188h when set.
    public var ioPort: UInt16 {
        get { byte & 0x10 != 0 ? 0x0188 : 0x0088 }
        set { byte = (byte & ~0x10) | (newValue == 0x0188 ? 0x10 : 0) }
    }

    /// Bits 6-7.
    public var interrupt: Interrupt {
        get { Interrupt(rawValue: byte & 0xc0) ?? .int0 }
        set { byte = (byte & ~0xc0) | newValue.rawValue }
    }

    /// Bits 0-2; 4 to 7 all mean no ROM (SndOpt26Page::Set).
    public var rom: ROM {
        get { byte & 0x04 != 0 ? .notConnected : ROM(rawValue: byte & 0x07) ?? .notConnected }
        set { byte = (byte & ~0x07) | newValue.rawValue }
    }
}

/// The jumpers and DIP switches of the PC-9801-86 (opt86BRD): d_sound.cpp
/// s_io86, s_int86, s_id86 and the interrupt and ROM check boxes.
public struct Switches86: Equatable, Sendable {
    public var byte: UInt8

    public init(_ byte: UInt8) { self.byte = byte }

    /// The Defaults button of the 86 page (IDC_SND86DEF).
    public static let windowsDefault: UInt8 = 0x7f

    public enum Interrupt: UInt8, CaseIterable, Sendable {
        case int0 = 0x00, int41 = 0x04, int5 = 0x0c, int6 = 0x08
    }

    public static let ioPorts: [UInt16] = [0x0188, 0x0288]

    /// Bit 0: 0188h when set, 0288h when clear.
    public var ioPort: UInt16 {
        get { byte & 0x01 != 0 ? 0x0188 : 0x0288 }
        set { byte = (byte & ~0x01) | (newValue == 0x0188 ? 0x01 : 0) }
    }

    /// Bit 1: the board's BIOS ROM.
    public var hasROM: Bool {
        get { byte & 0x02 != 0 }
        set { byte = (byte & ~0x02) | (newValue ? 0x02 : 0) }
    }

    /// Bits 2-3.
    public var interrupt: Interrupt {
        get { Interrupt(rawValue: byte & 0x0c) ?? .int0 }
        set { byte = (byte & ~0x0c) | newValue.rawValue }
    }

    /// Bit 4: the board raises its interrupt.
    public var interruptEnabled: Bool {
        get { byte & 0x10 != 0 }
        set { byte = (byte & ~0x10) | (newValue ? 0x10 : 0) }
    }

    /// Bits 5-7, the sound ID's high digit 0...7 (0xe0 is 0x, 0x00 is 7x).
    public var soundID: Int {
        get { 7 - Int(byte >> 5) }
        set { byte = (byte & ~0xe0) | (UInt8(7 - max(0, min(7, newValue))) << 5) }
    }
}

/// The volume controls of the Speak Board (optSPBVR): d_sound.cpp
/// IDC_SPBVRL and IDC_SPBVRR.
public struct SpeakBoardVR: Equatable, Sendable {
    public var byte: UInt8

    public init(_ byte: UInt8) { self.byte = byte }

    public var left: Bool {
        get { byte & 0x01 != 0 }
        set { byte = (byte & ~0x01) | (newValue ? 0x01 : 0) }
    }

    public var right: Bool {
        get { byte & 0x02 != 0 }
        set { byte = (byte & ~0x02) | (newValue ? 0x02 : 0) }
    }
}

/// The DIP switches of the MPU-PC98II (optMPU98) and the S-MPU (opt_SMPU):
/// d_mpu98.cpp, I/O port list and s_int.
public struct MPUSwitches: Equatable, Sendable {
    public var byte: UInt8

    public init(_ byte: UInt8) { self.byte = byte }

    /// The Defaults button of both MIDI pages (IDC_MPUDEF): E0D0h, INT2.
    public static let windowsDefault: UInt8 = 0x82

    public enum Interrupt: UInt8, CaseIterable, Sendable {
        case int0 = 0, int1 = 1, int2 = 2, int5 = 3
    }

    /// C0D0h to FCD0h in steps of 400h.
    public static let ioPorts: [UInt16] = (0..<16).map { 0xc0d0 + UInt16($0) << 10 }

    /// Bits 4-7: the port's index in ioPorts.
    public var ioPort: UInt16 {
        get { 0xc0d0 + UInt16(byte >> 4) << 10 }
        set {
            let index = UInt8(truncatingIfNeeded: (Int(newValue) - 0xc0d0) >> 10) & 0x0f
            byte = (byte & 0x0f) | (index << 4)
        }
    }

    /// Bits 0-1.
    public var interrupt: Interrupt {
        get { Interrupt(rawValue: byte & 0x03) ?? .int0 }
        set { byte = (byte & ~0x03) | newValue.rawValue }
    }
}

/// The DIP switches of the PC-9861K serial board (pc9861_s, 3 bytes): S1
/// (channel 1 speed and mode), S2 (the interrupts) and S3 (channel 2):
/// d_serial.cpp s_int1, s_int2, s_sync and GetMode, and pc9861k.c.
public struct PC9861KSwitches: Equatable, Sendable {
    public var bytes: [UInt8]

    public init(_ bytes: [UInt8]) {
        self.bytes = bytes.count >= 3 ? Array(bytes.prefix(3)) : bytes + Array(repeating: 0, count: 3 - bytes.count)
    }

    /// NP2kai's default (pccore.c): both channels synchronous at 9600 bps,
    /// INT0 and INT5.
    public static let windowsDefault: [UInt8] = [0x17, 0x04, 0x17]

    /// Speeds in bps (pc9861k_speed in cbus/pc9861k.c).
    public static let speeds: [Int] = [75, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 76800]

    public enum Mode: UInt8, CaseIterable, Sendable {
        case synchronous = 0x03, asynchronous = 0x00, asynchronous16x = 0x01, asynchronous64x = 0x02
    }

    public enum Channel1Interrupt: UInt8, CaseIterable, Sendable {
        case int0 = 0x00, int1 = 0x02, int2 = 0x01, int3 = 0x03
    }

    public enum Channel2Interrupt: UInt8, CaseIterable, Sendable {
        case int0 = 0x00, int4 = 0x08, int5 = 0x04, int6 = 0x0c
    }

    /// The mode bits of channel 1 (S1) or 2 (S3).
    public func mode(channel: Int) -> Mode {
        Mode(rawValue: bytes[channel == 1 ? 0 : 2] & 0x03) ?? .asynchronous
    }

    /// The index into speeds of a channel, as the core reads it
    /// (pc9861k_getspeed). NP2kai for Windows' dialog shows it differently
    /// for asynchronous modes (SerialOpt61Page::SetMode tests the whole byte
    /// where the core tests bit 1); this follows the core.
    public func speedIndex(channel: Int) -> Int {
        let dip = Int(bytes[channel == 1 ? 0 : 2])
        var speed = ((~dip >> 2) & 0x0f) + 1
        if dip & 0x02 != 0 {
            speed = speed > 4 ? speed - 4 : 0
        }
        return min(speed, Self.speeds.count - 1)
    }

    /// Sets the speed and mode of a channel as the dialog does
    /// (SerialOpt61Page::GetMode); the byte's other bits are cleared, as
    /// there. Asynchronous modes cannot have the lowest speed, which comes
    /// out as the next one.
    public mutating func set(channel: Int, speedIndex: Int, mode: Mode) {
        var speed = max(0, min(speedIndex, Self.speeds.count - 1))
        if mode.rawValue & 0x02 != 0 {
            speed += 3
        } else if speed > 0 {
            speed -= 1
        }
        bytes[channel == 1 ? 0 : 2] = UInt8(((~speed) & 0x0f) << 2) | mode.rawValue
    }

    /// S2 bits 0-1.
    public var channel1Interrupt: Channel1Interrupt {
        get { Channel1Interrupt(rawValue: bytes[1] & 0x03) ?? .int0 }
        set { bytes[1] = (bytes[1] & ~0x03) | newValue.rawValue }
    }

    /// S2 bits 2-3.
    public var channel2Interrupt: Channel2Interrupt {
        get { Channel2Interrupt(rawValue: bytes[1] & 0x0c) ?? .int0 }
        set { bytes[1] = (bytes[1] & ~0x0c) | newValue.rawValue }
    }
}

/// The option sections of the Settings window's Board Options sheet: the
/// pages of NP2kai for Windows' Sound board option dialog that a board uses.
public enum BoardSection: String, CaseIterable, Sendable, Identifiable {
    case pc9801_14, pc9801_26K, pc9801_86, pc9801_118, mateXPCM, soundBlaster16, speakBoard, waveStar

    public var id: String { rawValue }

    /// The np2a.ini keys of the section (keys this build lacks are left
    /// out; both machine types have the same: CoreCatalogTests).
    public var keys: [String] {
        let keys: [String] = switch self {
        case .pc9801_14: ["SND14vol"]
        case .pc9801_26K: ["opt26BRD"]
        case .pc9801_86: ["opt86BRD"]
        case .pc9801_118: ["opt118io", "opt118id", "opt118dm", "opt118if", "opt118ip", "opt118im", "opt118ro"]
        case .mateXPCM: ["optwssid", "optwssdm", "optwssip"]
        case .soundBlaster16: ["optsb16p", "optsb16d", "optsb16i"]
        case .speakBoard: ["optSPBRD", "optSPBVR", "optSPBVL", "optSPB_X"]
        case .waveStar: ["optwsio", "optwsdm", "optwsirq", "optwspnp", "optwspcm"]
        }
        return keys.filter { CoreCatalog.sharedInfo($0) != nil }
    }

    /// The sections a sound board (SNDboard) reads, as the core resets the
    /// boards (fmboard_reset in sound/fmboard.c and the board*_reset
    /// functions it calls).
    public static func sections(forBoard id: UInt8) -> [BoardSection] {
        switch id {
        case 0x01: [.pc9801_14]
        case 0x02, 0x22, 0x32, 0x82, 0x83: [.pc9801_26K]
        case 0x04, 0x14: [.pc9801_86]
        case 0x06: [.pc9801_86, .pc9801_26K]
        case 0x08: [.pc9801_118]
        case 0x68: [.pc9801_86, .pc9801_118]
        case 0x20, 0x40, 0x30, 0x50: [.speakBoard]
        case 0x24: [.pc9801_86, .speakBoard]
        case 0x70: [.waveStar]
        case 0x60: [.mateXPCM]
        case 0x64: [.pc9801_86, .mateXPCM]
        case 0x41: [.soundBlaster16]
        case 0x44: [.pc9801_86, .soundBlaster16]
        case 0x45: [.pc9801_118, .soundBlaster16]
        case 0x46: [.pc9801_86, .pc9801_118, .soundBlaster16]
        case 0x43: [.mateXPCM, .soundBlaster16]
        case 0x42: [.pc9801_86, .mateXPCM, .soundBlaster16]
        default: []
        }
    }

    /// boardpx1_bind and boardpx2_bind attach all these ports regardless
    /// of the port jumper shared with the Speak and Spark boards.
    public static func fixedOPNPorts(forBoard id: UInt8) -> [Int] {
        switch id {
        case 0x30: [0x088, 0x188, 0x488, 0x588]
        case 0x50: [0x088, 0x188, 0x288, 0x488, 0x588]
        default: []
        }
    }

    /// Only reset controls that apply to the selected board and engine.
    /// A PX still shares the interrupt and ROM bits of optSPBRD.
    public static func restoringDefaults(forBoard id: UInt8, in settings: MachineSettings) -> MachineSettings {
        let fixed = !fixedOPNPorts(forBoard: id).isEmpty
        let keys = sections(forBoard: id).flatMap(\.keys).filter { key in
            switch key {
            case "optSPB_X": !fixed
            case "optSPBVR", "optSPBVL": settings.useFMGen != true
            default: true
            }
        }
        var result = settings.restoringDefaults(of: keys)
        if fixed {
            let mask = 0xc7 // interrupt and ROM
            result[number: "optSPBRD"] = (result[number: "optSPBRD"] & mask) | (settings[number: "optSPBRD"] & ~mask)
        }
        return result
    }

    /// The values of the Defaults button of the section's page in NP2kai
    /// for Windows (keys it does not set are absent; the PC-9801-14 page has
    /// no Defaults button).
    public var windowsDefaults: [String: String] {
        switch self {
        case .pc9801_14: [:]
        case .pc9801_26K: ["opt26BRD": "d1"]
        case .pc9801_86: ["opt86BRD": "7f"]
        case .pc9801_118:
            ["opt118io": "0188", "opt118id": "80", "opt118dm": "3", "opt118if": "12",
             "opt118ip": "12", "opt118im": "255", "opt118ro": "0"]
        case .mateXPCM: ["optwssid": "70", "optwssdm": "1", "optwssip": "3"]
        case .soundBlaster16: ["optsb16p": "d2", "optsb16d": "3", "optsb16i": "5"]
        case .speakBoard: ["optSPBRD": "d1", "optSPBVR": "00"]
        case .waveStar: ["optwsio": "0188", "optwsdm": "3", "optwsirq": "12", "optwspnp": "true", "optwspcm": "true"]
        }
    }
}

/// The values the option controls offer, as NP2kai for Windows' combo boxes
/// list them.
public enum BoardChoices {
    /// PC-9801-118 I/O port (s_io118).
    public static let ioPorts118: [Int] = [0x0088, 0x0188, 0x0288, 0x0388]
    /// Sound ID of the PC-9801-118 and Mate-X PCM (s_id118): 0x ... 8x.
    public static let soundIDs118: [Int] = (0...8).map { $0 << 4 }
    /// DMA channels (s_dma118).
    public static let dma118: [Int] = [0, 1, 3]
    /// FM interrupt as an IRQ number (s_int118f): INT0, INT41, INT5, INT6.
    public static let fmInterrupts118: [Int] = [3, 10, 12, 13]
    /// PCM interrupt (s_int118p): INT0, INT1, INT41, INT5.
    public static let pcmInterrupts118: [Int] = [3, 5, 10, 12]
    /// MIDI interrupt (s_int118m): none (255) or INT41.
    public static let midiInterrupts118: [Int] = [255, 10]
    /// Sound Blaster 16 port (s_iosb16): 20D2h ... 20DEh, stored as the low
    /// byte.
    public static let ioPortsSB16: [Int] = stride(from: 0xd2, through: 0xde, by: 2).map { $0 }
    /// DMA channels (s_dmasb16, s_dmawavestar).
    public static let dma03: [Int] = [0, 3]
    /// Interrupts (s_intsb16): INT0, INT1, INT41, INT5.
    public static let interruptsSB16: [Int] = [3, 5, 10, 12]
    /// WaveStar I/O port (s_iowavestar).
    public static let ioPortsWaveStar: [Int] = [0x0188, 0x0288]
    /// WaveStar interrupt (s_irqwavestar): INT5, INT6.
    public static let interruptsWaveStar: [Int] = [12, 13]

    /// The PC-98 interrupt name of an IRQ number (the IDS_INT*IRQ* strings):
    /// INT0 is IRQ 3, INT1 5, INT2 6, INT3 9, INT41 10, INT42 11, INT5 12,
    /// INT6 13.
    public static func interruptName(irq: Int) -> String {
        switch irq {
        case 3: "INT0"
        case 5: "INT1"
        case 6: "INT2"
        case 9: "INT3"
        case 10: "INT41"
        case 11: "INT42"
        case 12: "INT5"
        case 13: "INT6"
        default: "IRQ \(irq)"
        }
    }
}
