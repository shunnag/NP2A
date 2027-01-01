# PC-98 floppy BIOS transfers and drive settings

The internal BIOS and the controller's direct I/O path share state.
These changes are confined to [bios1b.c](../../Sources/NP2Core/patched/bios/bios1b.c).
NP2kai `5939e0c6` and [NP21/W rev108β8](https://simk98.github.io/np21w/download.html)
have the same five patterns in their sources. The measurements below
are from NP2A. Tests on physical PC-98s and on the Windows ports are
pending.

## Reproduce

Run `Scripts/test-core-devices`. [floppy.inc](../../Tests/CoreBench/Devices/floppy.inc)
creates raw images in a temporary directory. Its BIOS parameter tables
use MFM sectors of 256, 512 or 1,024 bytes. It compares every byte of
each image after the test, including both sides and guard sectors.

| Change | How to reproduce on the internal BIOS |
| --- | --- |
| [0215](../../Patches/NP2kai/0215-bios-floppy-padding.patch) | Fill the staging buffer with 83h. Issue AX=5590h, BX=37, CH=3 on a scratch sector. Bytes 37–1023 used to retain 83h. They must all be zero. |
| [0216](../../Patches/NP2kai/0216-bios-floppy-result-id.patch) | Read or verify sector 8 with MT on head 0. Stop at the last byte. ST0.HD must remain 0 while the result ID advances to head 1, sector 1. With MT off, request one extra byte. Expect carry, AH=30h and ST1.EN. |
| [0217](../../Patches/NP2kai/0217-bios-floppy-mode-bits.patch) | Eject the disks. Issue AX=0E15h and 8E1Ah on the 1 MB interface. Expect A5h at 0493h. AL contains four unit bits. After inserting media, check each bit with SENSE. |
| [0218](../../Patches/NP2kai/0218-bios-floppy-id-wrap.patch) | Seek to cylinder 76 once on a 77-cylinder raw 2HD. Repeat READ ID without SEEK for over two revolutions. It could report cylinders 77 and 78 or change the head. Keep reporting cylinder 76 and the selected head. |
| [0219](../../Patches/NP2kai/0219-bios-floppy-request-eot.patch) | Leave EOT=18 after a port command. A subsequent BIOS write on an eight-sector image used to return C0h. Pass the sector limit of each image request to the backend. The BIOS loop still gets its track limit from the guest's parameter table. |

The [PC-9800 Series Technical Data Book, BIOS, pp. 230–232](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookBIOS%2BOCR_1992.pdf#page=247)
describes MT and the end-of-cylinder status. The [transfer tables on
pp. 241–242](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookBIOS%2BOCR_1992.pdf#page=258)
and [pp. 259–260](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookBIOS%2BOCR_1992.pdf#page=276)
distinguish the ID from the selected head and specify padding.
See also pp. 250, 252, 268 and 270 for VERIFY and READ ID and
[pp. 271–273](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookBIOS%2BOCR_1992.pdf#page=288)
for the interface modes.

## DOS cross-check

Run [N98 /R](../en/dos.md) from a standard 8 × 1,024-byte 2HD boot disk.
On FreeDOS(98) 20220123, the first repeated READ ID test previously
returned success with CX=0301h and DX=0001h on a request for cylinder
zero. The corrected version stayed on cylinder zero in all 36 tested
combinations of CPU, GDC, clock and multiplier. A separate disposable
DOS test wrote 1, 37, 511, 1,023 and 1,024 bytes through INT 1Bh on
each CPU. All writes preserved the other sectors. The corrected version
zeroed the rest of the target sector in every partial write.

The results concern standard sector layouts. Keep direct FDC commands,
custom ID tracks, retry timing and diagnostic reads as separate tests
when deciding which patches to retire.
