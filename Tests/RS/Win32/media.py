"""Small PC-98 FAT12 data disks for the RS test tools.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import re
import struct
import zlib

# One 1024-byte cluster per sector. Only the fixed geometry and short
# names present in the checked NP21/W disks are needed. No host paths.
SIZE = 1232 * 1024
ROOT = 5 * 1024
DATA = 11 * 1024
END = (SIZE - DATA) // 1024 + 2
BPB = struct.pack("<HBHBHHBHHH", 1024, 1, 1, 2, 192, 1232, 0xfe, 2, 8, 2)


def short_name(name):
    if not re.fullmatch(r"[A-Z0-9_-]{1,8}(\.[A-Z0-9_-]{1,3})?", name):
        raise ValueError("Expected a DOS short name")
    base, _, ext = name.partition(".")
    return (base.ljust(8) + ext.ljust(3)).encode("ascii")


def read_disk(raw):
    """Read only verified images. Preserve all live files and folders."""
    fat = raw[1024:3072]
    if len(raw) != SIZE or raw[11:28] != BPB or fat != raw[3072:ROOT]:
        raise ValueError("Expected a PC-98 1232 KiB FAT12 volume")
    used = set()

    def chain(c):
        data = bytearray()
        while c < 0xff8:
            if not 2 <= c < END or c in used:
                raise ValueError("Invalid FAT12 cluster chain")
            used.add(c)
            start = DATA + (c - 2) * 1024
            data.extend(raw[start:start+1024])
            word, = struct.unpack_from("<H", fat, c * 3 // 2)
            c = (word >> (4 * (c & 1))) & 0xfff
        return bytes(data)

    def directory(table, depth):
        if depth > 3:
            raise ValueError("Unexpected driver directory depth")
        files = {}
        for i in range(0, len(table), 32):
            entry = table[i:i+32]
            if not entry[0]:
                break
            if entry[0] == 0xe5 or entry[:11] in (b".          ", b"..         ") or entry[11] == 8:
                continue
            name = ".".join(field.rstrip().decode("ascii") for field in (entry[:8], entry[8:11]) if field.strip())
            if entry[11] & 8 or name in files or short_name(name) != entry[:11]:
                raise ValueError("Unexpected FAT12 directory entry")
            cluster, length = struct.unpack_from("<HI", entry, 26)
            data = chain(cluster)
            if entry[11] & 16:
                files[name] = directory(data, depth + 1)
            elif not length or (length + 1023) // 1024 != len(data) // 1024:
                raise ValueError("Incorrect FAT12 file length")
            else:
                files[name] = data[:length]
        return files

    return directory(raw[ROOT:DATA], 0)


def floppy(files):
    """Build a data disk. Each nested dictionary occupies one directory sector."""
    image = bytearray(SIZE)
    image[:11] = b"\xeb\x3c\x90NP2A-RS "
    image[11:28] = BPB
    struct.pack_into("<BI11s8s", image, 38, 0x29, 0x98210001, b"NO NAME    ", b"FAT12   ")
    image[62:66] = b"\xfa\xf4\xeb\xfd"  # Halt if accidentally selected as the boot disk.
    image[510:512] = b"\x55\xaa"
    fat = bytearray(2048)
    fat[:3] = b"\xfe\xff\xff"
    cluster = 2

    def allocate(n):
        nonlocal cluster
        first = cluster
        if not n or first + n > END:
            raise ValueError("Files do not fit on one PC-98 disk")
        for j in range(n):
            offset, shift = cluster * 3 // 2, 4 * (cluster % 2)
            previous, = struct.unpack_from("<H", fat, offset)
            next_id = 0xfff if j + 1 == n else cluster + 1
            struct.pack_into("<H", fat, offset, previous | next_id << shift)
            cluster += 1
        return first, DATA + (first - 2) * 1024

    def directory(entries, offset, current, parent):
        if len(entries) > (30 if current else 192):
            raise ValueError("Too many files for the PC-98 data disk directory")

        def entry(name, first, size=0):
            nonlocal offset
            struct.pack_into("<11sB12xHHI", image, offset, name, 0x20 if size else 0x10, 0x5c21, first, size)
            offset += 32

        if current:
            entry(b".          ", current)
            entry(b"..         ", parent)
        for name, contents in entries.items():
            if isinstance(contents, dict):
                first, start = allocate(1)
                entry(short_name(name), first)
                directory(contents, start, first, current)
            else:
                first, start = allocate((len(contents) + 1023) // 1024)
                entry(short_name(name), first, len(contents))
                image[start:start+len(contents)] = contents

    directory(files, ROOT, 0, 0)
    image[1024:ROOT] = fat * 2
    if any(isinstance(data, dict) for data in files.values()):
        struct.pack_into("<I", image, 39, zlib.crc32(image[1024:]))
    return image


# All names refer to the verified disk images. Never auto-run an
# installer or make a choice of hardware on the user's behalf.
GUIDE = {
    "NPMOUSE": r"マウス        MOUSE.BAT （NPMOUSE\W2K\INSTALL.BAT を起動）",
    "NPDISP2K": r"画面          NPDISP2K\NPDISP.INF",
    "SND86WDM": r"86音源        SND86WDM\SND86WDM.INF",
    "NPSTOR": r"データ用SCSI  NPSTOR\NPSTOR.INF",
    "NPCLIP": r"文字の共有    NPCLIP\NPCLIP.INF",
    "HSTDRVNT": r"共有ドライブ  HSTDRVNT\HOSTDRV.INF",
    "NPJOY": r"ジョイパッド  NPJOY\NPJINST.EXE",
    "NPSYSPRT": r"システム      NPSYSPRT\NPSYSPRT.INF",
}


def setup_disk(utilities, drivers):
    """Combine local copies without changing any driver bytes."""
    contents = utilities.copy()
    lines = ["NP2A-RS  /  PC-9800版 Windows 2000", "",
             "必要な機器だけを選び、各フォルダの README.TXT を先にお読みください。",
             "Mac側の機器を設定し、ひとつずつ導入します。再起動の前にFDを抜いてください。", ""]
    for folder, text in GUIDE.items():
        disk = drivers.get(folder + ".HDM")
        if disk is not None:
            contents[folder] = read_disk(disk)
            lines.append(text)
    if len(contents) != len(utilities) + len(drivers) or not drivers:
        raise ValueError("Select at least one supported NP21/W archive")
    if "NPMOUSE" in contents:
        contents["MOUSE.BAT"] = b'@echo off\r\ncall "%~dp0NPMOUSE\\W2K\\INSTALL.BAT"\r\n'
    if "NPDISP2K" in contents or "SND86WDM" in contents:
        lines += ["", "画面と音源は「ハードウェアの追加と削除」の「ディスク使用」で指定します。"]
    if "NPDISP2K" in contents:
        lines.append("NPDISPを使用する場合はプライマリに設定し、２台目を無効にします。")
    lines += ["", "動作確認", "CHECK.BAT    CPU数・画面・音声・ディスク（テスト音が鳴ります）",
              "PCM.BAT      全CPUで音声データを計算（無音）",
              "DRAW.BAT     画面のピクセルを照合（16ビット以上）", ""]
    contents["START.TXT"] = "\r\n".join(lines).encode("cp932")
    image = floppy(contents)
    if read_disk(image) != contents:
        raise ValueError("Combined disk does not match the input files")
    return image
