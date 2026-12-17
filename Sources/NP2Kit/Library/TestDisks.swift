//
// TestDisks.swift: tiny original boot floppies for tests and the self-test.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// Generates disk images for tests. Nothing here comes from any PC-98
/// software: the boot sector is a few hand-assembled 8086 instructions.
public enum TestDisks {
    /// Size of a raw 1.25 MB 2HD image: 77 cylinders x 2 heads x 8 sectors
    /// x 1024 bytes.
    public static let raw2HDSize = 77 * 2 * 8 * 1024

    /// Text VRAM address of the message (row 12, column 20).
    public static let messageAddress: UInt32 = 0xA0000 + UInt32((12 * 80 + 20) * 2)

    /// Text VRAM address where typed characters appear (row 14, column 20).
    public static let echoAddress: UInt32 = 0xA0000 + UInt32((14 * 80 + 20) * 2)

    /// The default message.
    public static let defaultMessage = "NP2A BOOT TEST OK"

    /// Default PIT clock (2.4576 MHz, the clk_base setting's default).
    public static let defaultPITClock = 2_457_600

    /// The PIT divisor for a beep of hz at the given PIT clock.
    public static func toneDivisor(hz: Int, pitClock: Int = defaultPITClock) -> UInt16 {
        UInt16(clamping: max(pitClock / max(hz, 1), 0x80))
    }

    /// A register write to the sound board's YM2608 (OPNA), first register
    /// bank: the PC-9801-86 board's ports 188h (address) and 18Ah (data).
    public struct OPNAWrite: Sendable, Hashable {
        public var register: UInt8
        public var value: UInt8
        public init(_ register: UInt8, _ value: UInt8) {
            self.register = register
            self.value = value
        }
    }

    /// Master clock of the PC-9801-86 board's YM2608 (7.9872 MHz).
    public static let opnaMasterClock = 7_987_200

    /// Writes that play SSG channel A as a square wave of tone period period
    /// (1...4095), at full volume; see ssgFrequency(period:).
    public static func ssgTone(period: UInt16) -> [OPNAWrite] {
        [
            OPNAWrite(0x00, UInt8(period & 0xff)),          // channel A fine tune
            OPNAWrite(0x01, UInt8((period >> 8) & 0x0f)),   // channel A coarse tune
            OPNAWrite(0x08, 0x0f),                          // channel A volume 15
            OPNAWrite(0x07, 0xbe),                          // mixer: tone A only (port B output)
        ]
    }

    /// Frequency of SSG tone period period: master clock / (64 x period)
    /// (998.4 Hz at 125).
    public static func ssgFrequency(period: UInt16) -> Double {
        Double(opnaMasterClock) / (64 * Double(max(period, 1)))
    }

    /// The SSG tone period nearest to hz.
    public static func ssgPeriod(hz: Double) -> UInt16 {
        UInt16(clamping: max(1, min(4095, Int((Double(opnaMasterClock) / (64 * max(hz, 1))).rounded()))))
    }

    /// Writes that play FM channel 1 as a sine: algorithm 7 (every operator
    /// a carrier) with only operator 1 sounding (multiple 1, total level 0,
    /// fastest attack, no decay), keyed on at F-number fnum (0...2047) and
    /// block (0...7); see fmFrequency(fnum:block:). The other operators keep
    /// the total level 127 (silent) that a reset leaves.
    public static func fmTone(fnum: UInt16, block: UInt8) -> [OPNAWrite] {
        [
            OPNAWrite(0x22, 0x00),                          // LFO off
            OPNAWrite(0x27, 0x00),                          // channel 3 normal mode, timers off
            OPNAWrite(0xb0, 0x07),                          // channel 1: feedback 0, algorithm 7
            OPNAWrite(0xb4, 0xc0),                          // channel 1: left and right
            OPNAWrite(0x30, 0x01),                          // operator 1: detune 0, multiple 1
            OPNAWrite(0x40, 0x00),                          // total level 0
            OPNAWrite(0x50, 0x1f),                          // key scale 0, attack rate 31
            OPNAWrite(0x60, 0x00),                          // decay rate 0
            OPNAWrite(0x70, 0x00),                          // sustain rate 0
            OPNAWrite(0x80, 0x0f),                          // sustain level 0, release rate 15
            OPNAWrite(0x90, 0x00),                          // no SSG-type envelope
            OPNAWrite(0xa4, ((block & 7) << 3) | UInt8((fnum >> 8) & 7)), // block, F-number high
            OPNAWrite(0xa0, UInt8(fnum & 0xff)),            // F-number low
            OPNAWrite(0x28, 0x10),                          // key on: channel 1, operator 1
        ]
    }

    /// Frequency of an FM channel at F-number fnum and block: fnum x
    /// 2^(block - 1) x (master clock / 144) / 2^20 (999.55 Hz at fnum 0x49D,
    /// block 5).
    public static func fmFrequency(fnum: UInt16, block: UInt8) -> Double {
        Double(fnum) * pow(2, Double(block) - 1) * (Double(opnaMasterClock) / 144) / 1_048_576
    }

    /// The F-number and block nearest to hz (F-number 1024...2047 where the
    /// range allows).
    public static func fmSetting(hz: Double) -> (fnum: UInt16, block: UInt8) {
        let unit = (Double(opnaMasterClock) / 144) / 1_048_576
        for block in UInt8(0)...7 {
            let fnum = (hz / (unit * pow(2, Double(block) - 1))).rounded()
            if fnum < 2048 {
                return (UInt16(max(fnum, 1)), block)
            }
        }
        return (2047, 7)
    }

    /// A raw 2HD image whose boot sector clears the text screen and writes
    /// message (ASCII, up to 40 characters) at row 12, column 20 in white.
    /// With toneDivisor it then starts the beeper (PIT counter 1, square
    /// wave, at PIT clock / divisor Hz). Then it writes opnaWrites (at most
    /// 64) in order through the address and data ports registerPorts: by
    /// default the sound board's OPNA (the PC-9801-86's 188h and 18Ah), or
    /// another chip with the same register interface, such as the
    /// PC-9801-118's OPL3 (1488h and 1489h). Then it enables interrupts and
    /// loops reading keys through the BIOS (INT 18h, AH=0), writing every
    /// printable character it gets from row 14, column 20 on. The PC-98 BIOS
    /// loads the first 1024 bytes to 1FC0:0000 and jumps there.
    public static func bootFloppy(message: String = defaultMessage, toneDivisor: UInt16? = nil,
                                  opnaWrites: [OPNAWrite] = [],
                                  registerPorts: (address: UInt16, data: UInt16) = (0x188, 0x18a)) -> Data {
        precondition(opnaWrites.count <= 64, "at most 64 OPNA writes")
        let text = Array(message.utf8.prefix(40)).map { $0 < 0x20 || $0 > 0x7e ? UInt8(ascii: "?") : $0 }
        let messageOffset: UInt16 = 0x100
        // The OPNA writes, as register/value byte pairs, after the message.
        let tableOffset: UInt16 = 0x140
        let di = UInt16((12 * 80 + 20) * 2)
        let echo = UInt16((14 * 80 + 20) * 2)
        var code: [UInt8] = [
            0xfa,                   // cli
            0xfc,                   // cld
            0x0e,                   // push cs
            0x1f,                   // pop ds
            0xb8, 0x00, 0xa0,       // mov ax, 0A000h   (text VRAM: codes)
            0x8e, 0xc0,             // mov es, ax
            0x31, 0xff,             // xor di, di
            0xb9, 0xd0, 0x07,       // mov cx, 2000
            0xb8, 0x20, 0x00,       // mov ax, 0020h    (space)
            0xf3, 0xab,             // rep stosw
            0xb8, 0x00, 0xa2,       // mov ax, 0A200h   (text VRAM: attributes)
            0x8e, 0xc0,             // mov es, ax
            0x31, 0xff,             // xor di, di
            0xb9, 0xd0, 0x07,       // mov cx, 2000
            0xb8, 0xe1, 0x00,       // mov ax, 00E1h    (white, visible)
            0xf3, 0xab,             // rep stosw
            0xb8, 0x00, 0xa0,       // mov ax, 0A000h
            0x8e, 0xc0,             // mov es, ax
            0xbf, UInt8(di & 0xff), UInt8(di >> 8),                      // mov di, row 12 col 20
            0xbe, UInt8(messageOffset & 0xff), UInt8(messageOffset >> 8), // mov si, message
            0xb4, 0x00,             // mov ah, 0
            0xac,                   // next: lodsb
            0x84, 0xc0,             // test al, al
            0x74, 0x03,             // jz done
            0xab,                   // stosw
            0xeb, 0xf8,             // jmp next
        ]                           // done:
        if let toneDivisor {
            code += [
                0xb0, 0x76,         // mov al, 76h      (counter 1, LSB+MSB, mode 3)
                0xe6, 0x77,         // out 77h, al      (PIT control)
                0xb8, UInt8(toneDivisor & 0xff), UInt8(toneDivisor >> 8), // mov ax, divisor
                0xe6, 0x73,         // out 73h, al      (counter 1)
                0x88, 0xe0,         // mov al, ah
                0xe6, 0x73,         // out 73h, al
                0xb0, 0x06,         // mov al, 06h      (port C bit 3 = 0: beeper on)
                0xe6, 0x37,         // out 37h, al
            ]
        }
        if !opnaWrites.isEmpty {
            code += [
                0xbe, UInt8(tableOffset & 0xff), UInt8(tableOffset >> 8),  // mov si, table
                0xb9, UInt8(opnaWrites.count), 0x00,                     // mov cx, count
                0xad,               // write: lodsw     (AL = register, AH = value)
                0xba, UInt8(registerPorts.address & 0xff), UInt8(registerPorts.address >> 8), // mov dx, address port
                0xee,               // out dx, al
                0x88, 0xe0,         // mov al, ah
                0xba, UInt8(registerPorts.data & 0xff), UInt8(registerPorts.data >> 8),       // mov dx, data port
                0xee,               // out dx, al
                0xe2, 0xf3,         // loop write
            ]
        }
        code += [
            0xbf, UInt8(echo & 0xff), UInt8(echo >> 8), // mov di, row 14 col 20
            0xfb,                   // sti
            0xb4, 0x00,             // key: mov ah, 0
            0xcd, 0x18,             // int 18h          (wait for a key: AL = character)
            0x3c, 0x20,             // cmp al, 20h
            0x72, 0xf8,             // jb key
            0x3c, 0x7e,             // cmp al, 7Eh
            0x77, 0xf4,             // ja key
            0x32, 0xe4,             // xor ah, ah
            0xab,                   // stosw
            0xeb, 0xef,             // jmp key
        ]
        precondition(code.count <= Int(messageOffset))
        code += [UInt8](repeating: 0x90, count: Int(messageOffset) - code.count)
        code += text + [0]
        if !opnaWrites.isEmpty {
            code += [UInt8](repeating: 0, count: Int(tableOffset) - code.count)
            for write in opnaWrites {
                code += [write.register, write.value]
            }
        }
        var image = Data(count: raw2HDSize)
        image.replaceSubrange(0..<code.count, with: code)
        return image
    }

    /// Writes the boot floppy to url (extension .hdm recommended: raw
    /// images are recognised by extension).
    public static func writeBootFloppy(to url: URL, message: String = defaultMessage, toneDivisor: UInt16? = nil,
                                       opnaWrites: [OPNAWrite] = [],
                                       registerPorts: (address: UInt16, data: UInt16) = (0x188, 0x18a)) throws {
        try bootFloppy(message: message, toneDivisor: toneDivisor, opnaWrites: opnaWrites,
                       registerPorts: registerPorts).write(to: url)
    }

    /// Reads characters from text VRAM bytes (code, attribute pairs are
    /// not needed: pass the bytes at a text VRAM address); non-ASCII cells
    /// become spaces and trailing spaces are removed.
    public static func text(fromTextVRAM bytes: [UInt8]) -> String {
        let codes = stride(from: 0, to: bytes.count - 1, by: 2).map { (0x20...0x7e).contains(bytes[$0]) ? bytes[$0] : UInt8(ascii: " ") }
        var string = String(decoding: codes, as: UTF8.self)
        while string.last == " " { string.removeLast() }
        return string
    }
}
