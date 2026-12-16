//
// TestDisks.swift: a tiny original boot floppy for tests and the self-test.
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

    /// The default message.
    public static let defaultMessage = "NP2A BOOT TEST OK"

    /// A raw 2HD image whose boot sector clears the text screen, writes
    /// message (ASCII, up to 40 characters) at row 12, column 20 in white,
    /// and halts in a loop. The PC-98 BIOS loads the first 1024 bytes to
    /// 1FC0:0000 and jumps there.
    public static func bootFloppy(message: String = defaultMessage) -> Data {
        let text = Array(message.utf8.prefix(40)).map { $0 < 0x20 || $0 > 0x7e ? UInt8(ascii: "?") : $0 }
        let messageOffset: UInt16 = 0x40
        let di = UInt16((12 * 80 + 20) * 2)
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
            0xeb, 0xfe,             // done: jmp done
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
    public static func writeBootFloppy(to url: URL, message: String = defaultMessage) throws {
        try bootFloppy(message: message).write(to: url)
    }
}
