"""Small PC-98 FAT12 data disks for the RS test tools.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import re
import struct
import zlib

# The Win32 console kit and the Mac window reader check the same records.
# Each entry lists the display tag, calls, checked panels, features and task.
GDI_PROBES = {
    "text": (0x52535458, 8192, 7, "TEXT", "Japanese and Latin text"),
    "fx": (0x52534658, 1024, 8, "EFFECTS", "gradients, alpha, colour keys and lines"),
    "scale": (0x52535343, 1024, 8, "SCALE", "clipped and overlapping stretches"),
    "lines": (0x52534c4e, 2048, 18, "EFFECTS", "integer lines in eight directions and split clips"),
    "index": (0x52534958, 512, 121, "SCALE", "colour tables, scan directions and stretch modes"),
    "oval": (0x52534f56, 6144, 768, "EFFECTS", "GDI ellipses, mirrored axes, pen widths and clips"),
    "box": (0x52534258, 1152, 96, "EFFECTS", "GDI rectangles, polygons and split clips"),
    "lmix": (0x52534c4d, 6272, 49, "EFFECTS", "eight directions and clipped lines in 16 mix modes"),
    "rop": (0x52535250, 960, 48, "BLIT EFFECTS", "pattern and source copies, lines and ellipses in 16 mix modes"),
    "upload": (0x52535550, 48, 48, "BLIT", "bottom-up and top-down DIB copies across page boundaries"),
}

# Keep the RSGDI 1 disk and logs reproducible. Extra window tests use
# a separate FD and an independent pixel-by-pixel Mac reference.
GDI_SCREEN_PROBES = {
    **GDI_PROBES,
    "bmix": (0x5253424d, 9344, 97, "EFFECTS", "clipped rectangle outlines in 16 mix modes"),
    "omix": (0x52534f4d, 12416, 193, "EFFECTS", "overlapping solid and hollow ellipses in 16 mix modes"),
}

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
def audio_tools(name, archive):
    """Recreate the original long names on the guest, keeping FAT12 short names.
    PREP only copies files to a new directory. Leave PATCH.BAT and the
    installation decision to the user after reading the original notes.
    """
    root, folder, driver, files = {
        "MPUWDM": ("MPUPC98II_W2K", "RSMPU", "msmpu401",
                   ["MSMPU98.EXE", "PORTM98.EXE", "mpu98ii.inf"]),
        "SB16WDM": ("SB16_98_W2K", "RSSB16", "ctlsb16",
                    ["CTLSB1698.EXE", "PORTC98.EXE", "wdma_ctl98.inf", "gameport_ctl98.inf"]),
    }[name]
    aliases = {"CTLSB1698.EXE": "CTLSB16.EXE", "wdma_ctl98.inf": "SB16.INF",
               "gameport_ctl98.inf": "GAMEPORT.INF"}
    output = {}
    dest = "C:\\" + folder
    cmd = ["@echo off", "setlocal", r'set "cab=%SystemRoot%\Driver Cache\nec98\driver.cab"',
           'if not exist "%cab%" goto missing', f"if exist {dest} goto exists",
           f"md {dest}", "if errorlevel 1 goto error", f"pushd {dest}", "if errorlevel 1 goto error"]
    for filename in files + ["readme.txt", "patch.bat"]:
        source = aliases.get(filename, filename.upper())
        output[source] = archive.read(root + "/" + filename)
        cmd += [f'copy "%~dp0{source}" {filename} >nul', "if errorlevel 1 goto fail"]
    for sys in (driver, "portcls"):
        cmd += [f'expand "%cab%" -F:{sys}.sys .', f"if not exist {sys}.sys goto fail"]
    cmd += ["popd", f"echo Ready in {dest}. Read README.TXT before running PATCH.BAT.",
            "goto end", ":missing", 'echo Missing "%cab%". Check your Windows 2000 CD.',
            "goto end", ":exists", f"echo {dest} already exists. No files copied.",
            "goto end", ":fail", "popd", ":error", f"echo Preparation failed. Check {dest}.",
            ":end", "endlocal", "pause", ""]
    output["PREP.BAT"] = "\r\n".join(cmd).encode("ascii")
    return floppy(output)


GUIDE = {
    "NPMOUSE": r"マウス        MOUSE.BAT （NPMOUSE\W2K\INSTALL.BAT を起動）",
    "NPDISP2K": r"画面          NPDISP2K\NPDISP.INF",
    "SND86WDM": r"86音源        SND86WDM\SND86WDM.INF",
    "SB16WDM": r"SB16          SB16.BAT → C:\RSSB16",
    "MPUWDM": r"MPU-PC98II    MPU.BAT → C:\RSMPU",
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
    # The Windows 2000 Run dialog can ask for another disk when opening
    # nested batch files on PC-98 floppy media. Keep entry points at A:\.
    for folder, shortcut, script in (("NPMOUSE", "MOUSE.BAT", r"W2K\INSTALL.BAT"),
                                    ("SB16WDM", "SB16.BAT", "PREP.BAT"),
                                    ("MPUWDM", "MPU.BAT", "PREP.BAT")):
        if folder in contents:
            contents[shortcut] = f'@echo off\r\ncall "%~dp0{folder}\\{script}"\r\n'.encode("ascii")
    if "NPDISP2K" in contents or "SND86WDM" in contents:
        lines += ["", "画面と音源は「ハードウェアの追加と削除」の「ディスク使用」で指定します。"]
    if "NPDISP2K" in contents:
        lines.append("NPDISPを使用する場合はプライマリに設定し、２台目を無効にします。")
    if "SB16WDM" in contents or "MPUWDM" in contents:
        lines += ["", "音源の準備用バッチは Windows 2000 のドライバのコピーと配布ツールを用意します。",
                  "導入する場合だけ、作成したフォルダで README.TXT を確認後に PATCH.BAT を実行します。",
                  "SB16とMPU-PC98IIで同じ割り込みを使わないようにします。"]
    lines += ["", "動作確認", "CHECK.BAT    CPU数・画面・音声・ディスク（テスト音が鳴ります）",
              "RSINFO - -   音を出さずに出力先と番号を一覧表示",
              "RSINFO 0 -   PCMの0番だけ試聴",
              "RSINFO - 1   MIDIの1番だけ試聴（一覧にある場合）",
              "PCM.BAT      全CPUで音声データを計算（無音）",
              "DRAW.BAT     画面のピクセルを照合（16ビット以上）", ""]
    contents["START.TXT"] = "\r\n".join(lines).encode("cp932")
    image = floppy(contents)
    if read_disk(image) != contents:
        raise ValueError("Combined disk does not match the input files")
    return image
