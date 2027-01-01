# PC-98 fixed-disk checks through INT 1Bh

NP2kai `5939e0c6` and the [NP21/W rev108β8 sources](https://simk98.github.io/np21w/download.html)
both dispatch fixed-disk VERIFY to a success stub. The following
reproductions use NP2A's internal BIOS. Physical results, board ROMs
and Windows ports still need separate measurements.

## Reproduce without writing to a disk

Use a PC-98 DOS hard disk with extended SENSE (AH=84h). Read the boot
unit at 0000:0584h. For a unit in the 80h or A0h class, preserve AL,
call INT 1Bh with AH=84h and keep BX (bytes), CX (cylinders), DH (heads)
and DL (sectors per track). Stop on carry or missing geometry.

1. Point ES:BP at a DMA-safe sector buffer. Request one sector using
   AH=26h, CX=DX=0. Repeat into a different buffer with bit 7 of AL
   cleared. Compare the two results.
2. Restore AL and set the buffer to a known pattern. Use AH=01h at
   0/0/0 and AH=21h at (cylinders−1)/(heads−1)/(sectors−1). Both
   commands should clear carry and leave the pattern untouched.
3. Repeat AH=21h with DL equal to the sector count. Record carry and
   AH. Do not require every real board to use the same error number.
   The internal BIOS now returns carry and 78h. The previous behaviour
   was carry clear and AH=00h even for this invalid sector.

See the NEC [PC-9800 Technical Data Book, BIOS (1992)](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookBIOS%2BOCR_1992.pdf#page=305),
printed pp. 232, 277–278, 280–281 and 288. The book describes a
fixed-disk interface with a hardware retry bit. These patches model
visible reads and retries. They do not simulate mechanical seek time.
BX=0 keeps NP2kai's 64 KiB convention.

## Independent checks

Run `Scripts/test-core-devices`. The [device tests](../../Tests/CoreBench/Devices/fixeddisk.inc)
replace only temporary devices on IA-32 and i286. They inspect the
flags on the interrupt frame, call order, returned data and 64 KiB
of guest memory. The [patch order](../../Patches/NP2kai/review.md#起動ディスクpci)
lists 0202 before 0203. Other changes can be tried independently.

| Patch | Reproduction and expected result |
| --- | --- |
| [0202](../../Patches/NP2kai/0202-bios-disk-verify.patch) | Map logical IDE 0 to physical 2 or use SCSI 3. Read across a cylinder, then go one sector past the image. A missing medium returns 60h. An invalid span fails before a read. |
| [0203](../../Patches/NP2kai/0203-bios-disk-read-retry.patch) | Fail the middle of three sectors with B0h. AH=26h ends there, leaving only the first sector in RAM. AH=06h can recover after eight retries of that sector. CD reads and writes are unchanged. |
| [0204](../../Patches/NP2kai/0204-bios-disk-addresses.patch) | On the translated 255 × 255 IDE geometry, head and sector FFh must not select the next track or cylinder. Test native SCSI CHS on the same large device and SENSE on 31776 × 8 × 33 × 512 bytes. |
| [0205](../../Patches/NP2kai/0205-bios-scsi-sense-heads.patch) | Read AH=84h on 16 heads below and above 4096 cylinders. Compare the four BIOS bytes before and after. Retain an AH=24h override and direct edits. |
| [0206](../../Patches/NP2kai/0206-disk-image-transfer-range.patch) | On a private 32-sector fixed VHD or HDI the last 512 bytes fit. A 513-byte request starting there or an eight-sector format from LBA 25 must fail before modifying data, the footer or clocks. |
| [0207](../../Patches/NP2kai/0207-disk-image-geometry.patch) | Check HDI, NHD, THD, SLH, HDD, HDN and HDS geometry. Reject a sector size that narrows to zero and HDI/NHD data starting inside the header. Check a short file at read time. |

The SCSI work area has only four bytes per unit. If both the cylinder
and head counts need the shared nibble, AH=84h can recover the full
values only for an unchanged hardware entry. Raw table readers still
see the historical packed bytes. The image check in 0206 covers one
backend request at a time. It does not make a series of BIOS writes
atomic or change the separate dynamic VHD path.
