//
// AdvancedCatalog.swift: titles and descriptions of the Advanced pane's
// settings.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import NP2Kit

/// A setting as the Advanced pane shows it.
struct AdvancedEntry {
    let key: String
    let titleResource: LocalizedStringResource
    let descriptionResource: LocalizedStringResource

    var title: String { String(localized: titleResource) }
    var description: String { String(localized: descriptionResource) }
}

/// The Advanced pane's settings: SettingsPane.advanced.coreKeys and the
/// settings of other panes it shows as raw values too
/// (SettingsPane.advancedAlsoShows), in sections. Each description says
/// what the emulator core does with the value, from reading the code that
/// uses it (Vendor/NP2kai and Sources/NP2Core/port), not from upstream's
/// documentation, which covers few of them.
enum AdvancedCatalog {
    struct Section: Identifiable {
        let id: String
        let title: String
        let keys: [String]
    }

    static var sections: [Section] {
        [
            Section(id: "machine", title: String(localized: "Machine"), keys: ["DIPswtch", "MEMswtch", "USE_BIOS", "BIOSIOEM", "USERAM_D", "WINNTFIX", "MODELNUM", "SBEEPLEN", "SBEEPADJ", "clk_mult", "ExMemory", "SYSIOMSK"]),
            Section(id: "cpu", title: String(localized: "CPU"), keys: ["cpu_vend", "cpu_bran", "CONSTTSC", "USEMOVCS", "cpu_fami", "cpu_mode", "cpu_step", "cpu_feat", "cpu_f_ex", "cpu_fecx", "cpu_fxcx", "cpu_eflg", "cpu_brid"]),
            Section(id: "display", title: String(localized: "Display"), keys: ["GRCG_EGC", "color16b", "BG_COLOR", "FG_COLOR", "GDMELOFS", "GANBBSEX", "USEMODEX"]),
            Section(id: "sound", title: String(localized: "Sound"), keys: ["xspeaker", "optsb16A", "optMPUAT"]),
            Section(id: "drives", title: String(localized: "Drives"), keys: ["FDDRIVE1", "FDDRIVE2", "FDDRIVE3", "FDDRIVE4", "IDEBADDR", "CDDTSKIP", "RASCSI92"]),
            Section(id: "input", title: String(localized: "Input"), keys: ["keyrepeat_enable", "keyrepeat_delay", "keyrepeat_interval"]),
            Section(id: "gpib", title: String(localized: "GP-IB"), keys: ["GPIB_IRQ", "GPIBMODE", "GPIBADDR", "GPIBEXIO"]),
            Section(id: "fonts", title: String(localized: "Fonts"), keys: ["fontface"]),
        ]
    }

    /// Every key the sections list.
    static var keys: [String] { sections.flatMap(\.keys) }

    static func entry(_ key: String, in kind: CoreKind) -> AdvancedEntry? {
        switch key {
        case "DIPswtch":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("DIP switches", comment: "Advanced setting DIPswtch (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("The three DIP switch banks, SW1–SW3. Clearing SW3-8 selects the V30 and disables extended memory. The internal disks use SASI. Changes take effect at reset.", comment: "PC-9801, DIPswtch")
                            : LocalizedStringResource("The three DIP switch banks, SW1–SW3. Clear SW2-6 to use the IDE controller. Clearing SW3-8 selects V30 mode without extended memory. Changes take effect at reset.", comment: "PC-9821, DIPswtch"))
        case "MEMswtch":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Memory switches", comment: "Advanced setting MEMswtch (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The eight memory switch bytes, which the core writes to guest memory at A3FE2h onward (every fourth byte) at reset and copies back when the guest changes them. The core itself also reads bit 5 of memory switch 4, which enables the GP-IB BIOS, and an edit made here waits for the next reset.", comment: "Description of the advanced setting MEMswtch"))
        case "USE_BIOS":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Use a BIOS ROM image", comment: "Advanced setting USE_BIOS (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("Loads bios.rom from the ROM folder at reset. If this is off or the file is missing, the built-in BIOS is used.", comment: "PC-9801, USE_BIOS")
                            : LocalizedStringResource("Loads bios.rom from the ROM folder at reset. If this is off or the file is missing, the built-in BIOS is used. Loading an external IDE BIOS also requires this setting.", comment: "PC-9821, USE_BIOS"))
        case "BIOSIOEM":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("BIOS I/O emulation", comment: "Advanced setting BIOSIOEM (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("When the guest calls INT 18h, 1Bh or 1Ch of the built-in BIOS in virtual 8086 mode (for example, from an MS-DOS prompt under Windows), the BIOS performs its hardware port accesses as IN and OUT instructions executed by the guest, so that the protected-mode OS sees them.", comment: "Description of the advanced setting BIOSIOEM"))
        case "USERAM_D":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Use D0000h–DFFFFh as RAM", comment: "Advanced setting USERAM_D (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("Uses D0000h–DFFFFh as RAM at reset. Loading the GP-IB BIOS reserves D4000h–D5FFFh for ROM.", comment: "PC-9801, USERAM_D")
                            : LocalizedStringResource("Uses D0000h–DFFFFh as RAM at reset. Loading the IDE or GP-IB BIOS reserves D8000h–D9FFFh or D4000h–D5FFFh respectively for ROM.", comment: "PC-9821, USERAM_D"))
        case "WINNTFIX":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Windows NT 3.50 IDE workaround", comment: "Advanced setting WINNTFIX (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("When the IDE interface is connected and neither IDE channel has a slave device, the BIOS setup writes the drive information that Windows NT 3.50 needs to the BIOS work area (0457h and 05B0h).", comment: "Description of the advanced setting WINNTFIX"))
        case "MODELNUM":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("PC-9821 model number", comment: "Advanced setting MODELNUM (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("A nonzero value is written at reset to F8E80h+3Fh, the PC-9821 model ID byte of the BIOS area. With 0, the byte keeps the value the BIOS gives it.", comment: "Description of the advanced setting MODELNUM"))
        case "SBEEPLEN":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Startup beep length", comment: "Advanced setting SBEEPLEN (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Sets the length of the beep that the built-in ITF plays at startup, by patching the ITF's length byte at reset. With 0, the ITF keeps its own length.", comment: "Description of the advanced setting SBEEPLEN"))
        case "SBEEPADJ":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Scale the startup beep with the CPU clock", comment: "Advanced setting SBEEPADJ (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("At reset, multiplies the startup beep length (SBEEPLEN, or the ITF's own length when that is 0) by the clock multiplier divided by 10, limited to 1–255.", comment: "Description of the advanced setting SBEEPADJ"))
        case "clk_mult":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPU clock multiplier", comment: "Advanced setting clk_mult (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The CPU clock is the base clock times this multiplier. At reset, the effective range is 1–1747 for 2.4576 MHz and 1–2048 for 1.9968 MHz. The startup beep adjustment (SBEEPADJ) uses the configured value.", comment: "Description of the advanced setting clk_mult"))
        case "ExMemory":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Extended memory", comment: "Advanced setting ExMemory (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("Up to 13 MB of extended memory for the 80286. The V30 ignores this value but keeps it for the 80286.", comment: "PC-9801, ExMemory")
                            : LocalizedStringResource("Up to 4000 MB of extended memory. The built-in memory check is adjusted at 256 MB and above. The setting is ignored in V30 mode.", comment: "PC-9821, ExMemory"))
        case "SYSIOMSK":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("System I/O port mask", comment: "Advanced setting SYSIOMSK (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Decides which I/O addresses reach the built-in system devices; only the high byte is used. A port reaches them when its high byte shares no bit with 0Ch or with this high byte, so FF00h limits them to 0000h–00FFh (full 16-bit decoding, as on the PC-9821), and a high byte of 00h leaves aliases such as 0100h–03FFh.", comment: "Description of the advanced setting SYSIOMSK"))
        case "cpu_vend":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID vendor string", comment: "Advanced setting cpu_vend (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Replaces the vendor string that CPUID function 0 returns, up to 12 characters padded with spaces; when empty, the core picks GenuineIntel or AuthenticAMD from the CPU family and model, or \"Neko Project\" for other values. With AuthenticAMD, CPUID functions 80000000h and 80000001h also report the vendor and the family, model and stepping.", comment: "Description of the advanced setting cpu_vend"))
        case "cpu_bran":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID brand string", comment: "Advanced setting cpu_bran (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Replaces the processor brand string; when empty, the core uses the string for the CPU family and model, or \"Neko Processor\". CPUID functions 80000002h–80000004h return this string followed by a space and the current CPU clock, such as \"400 MHz\".", comment: "Description of the advanced setting cpu_bran"))
        case "CONSTTSC":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Constant-rate TSC", comment: "Advanced setting CONSTTSC (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Makes RDTSC count at the maximum CPU clock even while the emulator runs the CPU at a lower multiplier; when off, the counter follows the current multiplier. In this build the multiplier never drops below its maximum (NP2kai's asynchronous CPU mode is not compiled in), so the setting has no visible effect.", comment: "Description of the advanced setting CONSTTSC"))
        case "USEMOVCS":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Allow MOV CS", comment: "Advanced setting USEMOVCS (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Lets the MOV instruction load the CS register (opcode 8Eh with CS as the destination), as on the 8086. When off, that instruction raises an invalid-opcode exception (#UD).", comment: "Description of the advanced setting USEMOVCS"))
        case "cpu_fami":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID family", comment: "Advanced setting cpu_fami (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The family that CPUID function 1 reports (the low 4 bits in EAX bits 8–11, the rest in bits 20–27); together with the model it also picks the default vendor and brand strings. If family, model, stepping and both EDX feature words are all 0, the core ignores every CPUID setting and reports a Pentium III signature with all the features it implements.", comment: "Description of the advanced setting cpu_fami"))
        case "cpu_mode":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID model", comment: "Advanced setting cpu_mode (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The model that CPUID function 1 reports (the low 4 bits in EAX bits 4–7, the next 4 bits in bits 16–19); together with the family it also picks the default vendor and brand strings. If family, model, stepping and both EDX feature words are all 0, the core ignores every CPUID setting and reports a Pentium III signature with all the features it implements.", comment: "Description of the advanced setting cpu_mode"))
        case "cpu_step":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID stepping", comment: "Advanced setting cpu_step (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The stepping that CPUID function 1 reports in EAX bits 0–3. If family, model, stepping and both EDX feature words are all 0, the core ignores every CPUID setting and reports a Pentium III signature with all the features it implements.", comment: "Description of the advanced setting cpu_step"))
        case "cpu_feat":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID feature flags (EDX)", comment: "Advanced setting cpu_feat (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The feature flags that CPUID function 1 returns in EDX; only the bits the core implements are kept (FPU, VME, TSC, CX8, SEP, CMOV, MMX, FXSR, SSE, CLFSH and SSE2). Clearing a bit also disables the matching instructions; for example, MMX instructions then raise #UD.", comment: "Description of the advanced setting cpu_feat"))
        case "cpu_f_ex":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID extended feature flags (EDX)", comment: "Advanced setting cpu_f_ex (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The feature flags that CPUID function 80000001h returns in EDX; only 3DNow! (bit 31) and Extended 3DNow! (bit 30) are kept, and they also enable those instructions.", comment: "Description of the advanced setting cpu_f_ex"))
        case "cpu_fecx":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID feature flags (ECX)", comment: "Advanced setting cpu_fecx (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The feature flags that CPUID function 1 returns in ECX; only SSE3, SSSE3, SSE4.1, SSE4.2 and POPCNT are kept, and they also enable those instructions.", comment: "Description of the advanced setting cpu_fecx"))
        case "cpu_fxcx":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID extended feature flags (ECX)", comment: "Advanced setting cpu_fxcx (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The feature flags that CPUID function 80000001h returns in ECX; only SSE4a (bit 6) is kept, and it also enables the SSE4a instructions.", comment: "Description of the advanced setting cpu_fxcx"))
        case "cpu_eflg":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("EFLAGS bits the guest cannot set", comment: "Advanced setting cpu_eflg (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("EFLAGS bits that the guest cannot change; only the AC flag (bit 18, 00040000h) is honored. The 386 presets set it, so that AC cannot be set, as on a real 386.", comment: "Description of the advanced setting cpu_eflg"))
        case "cpu_brid":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("CPUID brand ID", comment: "Advanced setting cpu_brid (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The value that CPUID function 1 returns in EBX, with the brand index in bits 0–7. When the CLFSH feature flag is set, the core also puts the cache line size (8) in bits 8–15.", comment: "Description of the advanced setting cpu_brid"))
        case "GRCG_EGC":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Graphic charger (GRCG/EGC)", comment: "Advanced setting GRCG_EGC (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("Selects the graphic charger (0 for none, 1 for GRCG, 2 for GRCG+, 3 for EGC).", comment: "PC-9801, GRCG_EGC")
                            : LocalizedStringResource("PC-9821 always uses the EGC. The graphic charger can be selected in PC-9801 mode.", comment: "PC-9821, GRCG_EGC"))
        case "color16b":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("16-color board (PC-9801-24)", comment: "Advanced setting color16b (np2a.ini key)"),
                          descriptionResource: kind == .pc9801
                            ? LocalizedStringResource("Enables the PC-9801-24 analog 16-color graphics board.", comment: "PC-9801, color16b")
                            : LocalizedStringResource("PC-9821 always supports 16 analog colors. This option can be changed in PC-9801 mode.", comment: "PC-9821, color16b"))
        case "BG_COLOR":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("LCD background color", comment: "Advanced setting BG_COLOR (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("In LCD display mode, the color of black (unlit) pixels, as RRGGBB. The 15 LCD shades run from this color to the foreground color, and swap when the LCD mode's reverse bit is set.", comment: "Description of the advanced setting BG_COLOR"))
        case "FG_COLOR":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("LCD foreground color", comment: "Advanced setting FG_COLOR (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("In LCD display mode, the color of the brightest (lit) pixels, as RRGGBB. The 15 LCD shades run from the background color to this color, and swap when the LCD mode's reverse bit is set.", comment: "Description of the advanced setting FG_COLOR"))
        case "GDMELOFS":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("WAB I/O port offset", comment: "Advanced setting GDMELOFS (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("A value added to the I/O addresses at which WAB, WSN and GA-98NB window accelerators expose their VGA registers (40E0h–4FE0h in steps of 100h, and 54E0h, 55E0h, 58E0h, 59E0h and 5AE0h). WSN-type boards always use 2 and ignore this setting.", comment: "Description of the advanced setting GDMELOFS"))
        case "GANBBSEX":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("GA-98NB 1600 × 1024 big screen extension", comment: "Advanced setting GANBBSEX (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("With a GA-98NB window accelerator, shows a 1600 × 1024 screen when the board is in 8-bit or 16-bit color at a width of 1024 or 1280 with a line pitch of 1600 pixels.", comment: "Description of the advanced setting GANBBSEX"))
        case "USEMODEX":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("VGA MODE X support", comment: "Advanced setting USEMODEX (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Installs a minimal PC/AT VGA BIOS (INT 10h) and also maps the window accelerator's VGA registers at the PC/AT ports 3C0h–3CFh, 3B4h, 3B5h, 3BAh, 3D4h, 3D5h and 3DAh. INT 10h function 00h with mode 13h switches the window accelerator to MODE X with VRAM at A0000h.", comment: "Description of the advanced setting USEMODEX"))
        case "xspeaker":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Swap left and right speakers", comment: "Advanced setting xspeaker (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Swaps the left and right channels of the sound output. With a Speak Board, a PC-9801-86 with Speak Board or a Spark Board, it is combined with that board's own reverse setting (optSPB_X), so turning both on cancels the swap.", comment: "Description of the advanced setting xspeaker"))
        case "optsb16A":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Sound Blaster 16 at PC/AT ports", comment: "Advanced setting optsb16A (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("With a Sound Blaster 16 installed, also maps its DSP (226h, 22Ah, 22Ch–22Fh), mixer (224h, 225h) and FM (388h–38Bh) ports at the PC/AT addresses, in addition to the PC-98 ones.", comment: "Description of the advanced setting optsb16A"))
        case "optMPUAT":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("MIDI interface at PC/AT MPU-401 ports", comment: "Advanced setting optMPUAT (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Also maps the MIDI interface at the PC/AT MPU-401 ports 330h and 331h: the MPU-PC98II when it is enabled, otherwise the S-MPU.", comment: "Description of the advanced setting optMPUAT"))
        case "FDDRIVE1":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Floppy disk drive 1 installed", comment: "Advanced setting FDDRIVE1 (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Bit 0 of the installed floppy drive mask. When off, the floppy disk controller reports drive 1 as not connected, the BIOS equipment flags leave it out, and disk images cannot be inserted into it.", comment: "Description of the advanced setting FDDRIVE1"))
        case "FDDRIVE2":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Floppy disk drive 2 installed", comment: "Advanced setting FDDRIVE2 (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Bit 1 of the installed floppy drive mask. When off, the floppy disk controller reports drive 2 as not connected, the BIOS equipment flags leave it out, and disk images cannot be inserted into it.", comment: "Description of the advanced setting FDDRIVE2"))
        case "FDDRIVE3":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Floppy disk drive 3 installed", comment: "Advanced setting FDDRIVE3 (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Bit 2 of the installed floppy drive mask. When off, the floppy disk controller reports drive 3 as not connected, the BIOS equipment flags leave it out, and disk images cannot be inserted into it.", comment: "Description of the advanced setting FDDRIVE3"))
        case "FDDRIVE4":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Floppy disk drive 4 installed", comment: "Advanced setting FDDRIVE4 (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Bit 3 of the installed floppy drive mask. When off, the floppy disk controller reports drive 4 as not connected, the BIOS equipment flags leave it out, and disk images cannot be inserted into it.", comment: "Description of the advanced setting FDDRIVE4"))
        case "IDEBADDR":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("IDE BIOS address", comment: "Advanced setting IDEBADDR (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("With IDE connected, the 8 KB IDE BIOS is placed at this value × 1000h (D8h places it at D8000h), and 0 places no IDE BIOS. The core loads a real IDE BIOS ROM there when the ROM settings allow it and the file exists, and otherwise its built-in substitute.", comment: "Description of the advanced setting IDEBADDR"))
        case "CDDTSKIP":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Skip data tracks in CD audio playback", comment: "Advanced setting CDDTSKIP (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("During CD-DA playback from an IDE CD-ROM drive, when the play position enters a data track, plays silence and jumps to the start of the next track (or back to the first track after the last one). When off, playback reads through data tracks as audio.", comment: "Description of the advanced setting CDDTSKIP"))
        case "RASCSI92":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("RaSCSI .hdn images with 32 sectors per track", comment: "Advanced setting RASCSI92 (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Sets the geometry the core assumes for RaSCSI .hdn SCSI disk images (for the NEC PC-9801-55): 8 heads with 32 sectors per track when on, or 25 when off, with 512-byte sectors. It is read when the image is opened.", comment: "Description of the advanced setting RASCSI92"))
        case "keyrepeat_enable":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Emulated key repeat", comment: "Advanced setting keyrepeat_enable (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Repeats the most recently pressed key while it is held, by sending its release and press codes to the keyboard interface at the repeat interval. Keys that the core marks as non-repeating are not repeated.", comment: "Description of the advanced setting keyrepeat_enable"))
        case "keyrepeat_delay":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Key repeat delay", comment: "Advanced setting keyrepeat_delay (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Milliseconds from pressing a key to its first repeat. If it is shorter than the repeat interval, keys never repeat.", comment: "Description of the advanced setting keyrepeat_delay"))
        case "keyrepeat_interval":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Key repeat interval", comment: "Advanced setting keyrepeat_interval (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Milliseconds between repeats while a key is held.", comment: "Description of the advanced setting keyrepeat_interval"))
        case "GPIB_IRQ":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("GP-IB interrupt (IRQ)", comment: "Advanced setting GPIB_IRQ (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The IRQ that the emulated GP-IB board reports in its switch register (port 99h, bits 6–7). The board exists only when bit 5 of memory switch 4 is set and gpib.rom is in the ROM folder, and its emulation is a stub that raises no interrupts.", comment: "Description of the advanced setting GPIB_IRQ"))
        case "GPIBMODE":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("GP-IB mode", comment: "Advanced setting GPIBMODE (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("Whether the emulated GP-IB board reports itself as master (1) or slave (0) in its switch register (port 99h, bit 5). The board exists only when bit 5 of memory switch 4 is set and gpib.rom is in the ROM folder, and its emulation is a stub that raises no interrupts.", comment: "Description of the advanced setting GPIBMODE"))
        case "GPIBADDR":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("GP-IB address", comment: "Advanced setting GPIBADDR (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("The GP-IB address that the emulated board reports in its switch register (port 99h, bits 0–4). The board exists only when bit 5 of memory switch 4 is set and gpib.rom is in the ROM folder, and its emulation is a stub that raises no interrupts.", comment: "Description of the advanced setting GPIBADDR"))
        case "GPIBEXIO":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("GP-IB extra I/O base address", comment: "Advanced setting GPIBEXIO (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("When nonzero, the emulated GP-IB board's 16 registers also appear at this I/O address and the 15 after it, in addition to C0h–CFh. The board exists only when bit 5 of memory switch 4 is set and gpib.rom is in the ROM folder, and its emulation is a stub that raises no interrupts.", comment: "Description of the advanced setting GPIBEXIO"))
        case "fontface":
            AdvancedEntry(key: key,
                          titleResource: LocalizedStringResource("Font for the substitute font ROM", comment: "Advanced setting fontface (np2a.ini key)"),
                          descriptionResource: LocalizedStringResource("When no font ROM provides the 16-dot characters, the core draws a substitute from macOS fonts and caches it as font.tmp in the ROM folder; this names the font (PostScript, family or full name) for its full-width characters, with Hiragino Sans as the fallback. The name is used only while font.tmp does not exist yet.", comment: "Description of the advanced setting fontface"))
        default:
            nil
        }
    }
}
