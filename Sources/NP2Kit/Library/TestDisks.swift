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

    /// A raw 2HD image whose boot sector clears the text screen and writes
    /// message (ASCII, up to 40 characters) at row 12, column 20 in white.
    /// With toneDivisor it then starts the beeper (PIT counter 1, square
    /// wave, at PIT clock / divisor Hz). Then it enables interrupts and
    /// loops reading keys through the BIOS (INT 18h, AH=0), writing every
    /// printable character it gets from row 14, column 20 on. The PC-98 BIOS
    /// loads the first 1024 bytes to 1FC0:0000 and jumps there.
    public static func bootFloppy(message: String = defaultMessage, toneDivisor: UInt16? = nil) -> Data {
        let text = Array(message.utf8.prefix(40)).map { $0 < 0x20 || $0 > 0x7e ? UInt8(ascii: "?") : $0 }
        let messageOffset: UInt16 = 0x100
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
        var image = Data(count: raw2HDSize)
        image.replaceSubrange(0..<code.count, with: code)
        return image
    }

    /// Writes the boot floppy to url (extension .hdm recommended: raw
    /// images are recognised by extension).
    public static func writeBootFloppy(to url: URL, message: String = defaultMessage, toneDivisor: UInt16? = nil) throws {
        try bootFloppy(message: message, toneDivisor: toneDivisor).write(to: url)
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
