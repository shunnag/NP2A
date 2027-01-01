// swift-tools-version: 6.2
//
// NP2A: native Apple-platform port of the NP2kai PC-98 emulator.
//
// The upstream source list and the define set below are the single place that
// decides what is compiled. Upstream sources are compiled from Vendor/NP2kai
// as upstream has them, except the few that NP2A-PATCHED-SOURCES names, which
// are compiled from patched copies (Patches/NP2kai). Scripts/check-upstream-sources,
// check-licenses, port-contract and patch-upstream read the marked arrays, so
// keep them as plain one-entry-per-line string literals.

import Foundation
import PackageDescription

// ymfm-fix is the default for both machines. Opt into cisc's separately
// licensed fmgen at build time to offer it as a second OPN synthesizer.
let withFmgen = Context.environment["NP2A_FMGEN"] == "1"
// The NP2A-RS branch replaces only the PC-9821 dispatcher. Reference
// builds intentionally omit the new engine, HVF and its compile flag.
let withRS = Context.environment["NP2A_RS"] != "0"

// The Sound Blaster 16 emulation (CT1741 DSP, CT1745 mixer and the SB16
// board) is compiled unless the package is built with NP2A_SB16=0, which
// leaves out its sources and SUPPORT_SOUND_SB16. Upstream guards all of its
// uses with that define, so no stand-ins are needed. NP21/W's history shows
// a change of licence for this code, so a distributor who wants to be
// conservative can drop it.
let withSB16 = Context.environment["NP2A_SB16"] != "0"

// MIDI output through NeiroKit's NeiroCore (a SoundFont synthesizer, MIT,
// the git submodule Vendor/NeiroKit) is compiled unless the package is built
// with NP2A_MIDI=0, which leaves out the dependency and NP2A_MIDI; the port's
// MIDI device (port/np2a_midi.c) then keeps the "no device" handle for every
// port, as before. The switch lets the package build without the submodule.
let withMIDI = Context.environment["NP2A_MIDI"] != "0"

// Upstream core sources common to both core builds, relative to
// Vendor/NP2kai: CMakeLists.txt NP2kai_common_sources, plus the core files
// that upstream lists only under its port source lists. Intentional
// omissions and their reasons are listed in Scripts/upstream-exclusions.txt.
// BEGIN NP2A-UPSTREAM-SOURCES
let upstreamSources: [String] = [
    "calendar.c",
    "keystat.c",
    "nevent.c",
    "pccore.c",
    "statsave.c",
    "timing.c",
    "bios/bios.c",
    "bios/bios09.c",
    "bios/bios0c.c",
    "bios/bios12.c",
    "bios/bios13.c",
    "bios/bios18.c",
    "bios/bios19.c",
    "bios/bios1a.c",
    "bios/bios1b.c",
    "bios/bios1c.c",
    "bios/bios1f.c",
    "bios/sxsibios.c",
    "cbus/amd98.c",
    "cbus/atapicmd.c",
    "cbus/board118.c",
    "cbus/board14.c",
    "cbus/board26k.c",
    "cbus/board86.c",
    "cbus/boardlol.c",
    "cbus/boardmo.c",
    "cbus/boardpx.c",
    "cbus/boardso.c",
    "cbus/boardspb.c",
    "cbus/boardws.c",
    "cbus/boardx2.c",
    "cbus/cbuscore.c",
    "cbus/cbuspnp.c",
    "cbus/cs4231io.c",
    "cbus/gpibio.c",
    "cbus/ideio.c",
    "cbus/mpu98ii.c",
    "cbus/pc9861k.c",
    "cbus/pcm86io.c",
    "cbus/sasiio.c",
    "cbus/scsicmd.c",
    "cbus/scsiio.c",
    "cbus/smpu98.c",
    "codecnv/eucsjis.c",
    "codecnv/eucucs2.c",
    "codecnv/jisucs2.c",
    "codecnv/sjiseuc.c",
    "codecnv/sjisucs2.c",
    "codecnv/tcswap16.c",
    "codecnv/tcswap32.c",
    "codecnv/ucs2sjis.c",
    "codecnv/ucs2ucs4.c",
    "codecnv/ucs2utf8.c",
    "codecnv/ucs4ucs2.c",
    "codecnv/ucs4utf8.c",
    "codecnv/utf8ucs2.c",
    "codecnv/utf8ucs4.c",
    "common/_memory.c",
    "common/bmpdata.c",
    "common/lstarray.c",
    "common/milstr.c",
    "common/mimpidef.c",
    "common/parts.c",
    "common/profile.c",
    "common/rect.c",
    "common/resize.c",
    "common/strres.c",
    "common/textfile.c",
    "common/wavefile.c",
    "diskimage/cddfile.c",
    "diskimage/fddfile.c",
    "diskimage/img_strres.c",
    "diskimage/cd/cdd_ccd.c",
    "diskimage/cd/cdd_cue.c",
    "diskimage/cd/cdd_iso.c",
    "diskimage/cd/cdd_mds.c",
    "diskimage/cd/cdd_nrg.c",
    "diskimage/fd/fdd_bkdsk.c",
    "diskimage/fd/fdd_d88.c",
    "diskimage/fd/fdd_dcp.c",
    "diskimage/fd/fdd_nfd.c",
    "diskimage/fd/fdd_vfdd.c",
    "diskimage/fd/fdd_xdf.c",
    "fdd/diskdrv.c",
    "fdd/fdd_mtr.c",
    "fdd/newdisk.c",
    "fdd/sxsi.c",
    "fdd/sxsicd.c",
    "fdd/sxsihdd.c",
    "fdd/sxsihdd_nvl.c",
    "font/font.c",
    "font/fontdata.c",
    "font/fontfm7.c",
    "font/fontmake.c",
    "font/fontpc88.c",
    "font/fontpc98.c",
    "font/fontv98.c",
    "font/fontx1.c",
    "font/fontx68k.c",
    "generic/cmjasts.c",
    "generic/cmndraw.c",
    "generic/cmver.c",
    "generic/dipswbmp.c",
    "generic/hostdrv.c",
    "generic/hostdrvs.c",
    "generic/hostdrv9x.c",
    "generic/hostdrvnt.c",
    "generic/hostdrvwincompat.c",
    "generic/keydisp.c",
    "generic/memdbg32.c",
    "generic/np2info.c",
    "generic/softkbd.c",
    "generic/unasm.c",
    "io/artic.c",
    "io/bmsio.c",
    "io/cgrom.c",
    "io/cpuio.c",
    "io/crtc.c",
    "io/dipsw.c",
    "io/dmac.c",
    "io/egc.c",
    "io/emsio.c",
    "io/epsonio.c",
    "io/fdc.c",
    "io/fdd320.c",
    "io/gdc.c",
    "io/gdc_pset.c",
    "io/gdc_sub.c",
    "io/iocore.c",
    "io/mouseif.c",
    "io/necio.c",
    "io/nmiio.c",
    "io/np2sysp.c",
    "io/pci/98graphbridge.c",
    "io/pci/cbusbridge.c",
    "io/pcidev.c",
    "io/pegc.c",
    "io/pic.c",
    "io/pit.c",
    "io/printif.c",
    "io/serial.c",
    "io/sysport.c",
    "io/upd4990.c",
    "lio/gcircle.c",
    "lio/gcopy.c",
    "lio/gline.c",
    "lio/gpaint.c",
    "lio/gpset.c",
    "lio/gput1.c",
    "lio/groll.c",
    "lio/gscreen.c",
    "lio/lio.c",
    "mem/dmav30.c",
    "mem/dmax86.c",
    "mem/memegc.c",
    "mem/memems.c",
    "mem/memepp.c",
    "mem/memtram.c",
    "mem/memvga.c",
    "mem/memvram.c",
    "sound/adpcmc.c",
    "sound/adpcmg.c",
    "sound/beepc.c",
    "sound/beepg.c",
    "sound/cs4231c.c",
    "sound/cs4231g.c",
    "sound/fmboard.c",
    "sound/oplgenc.c",
    "sound/oplgeng.c",
    "sound/opngenc.c",
    "sound/opngeng.c",
    "sound/opntimer.c",
    "sound/pcm86c.c",
    "sound/pcm86g.c",
    "sound/pcmmix.c",
    "sound/psggenc.c",
    "sound/psggeng.c",
    "sound/rhythmc.c",
    "sound/s98.c",
    "sound/sndcsec.c",
    "sound/sound.c",
    "sound/soundrom.c",
    "sound/ymzadpcmc.c",
    "sound/ymzadpcmg.c",
    "sound/tms3631c.c",
    "sound/tms3631g.c",
    "sound/getsnd/getmp3.c",
    "sound/getsnd/getogg.c",
    "sound/getsnd/getsmix.c",
    "sound/getsnd/getsnd.c",
    "sound/getsnd/getwave.c",
    "sound/mamebsd/np2compatible.cpp",
    "sound/mamebsd/np2interop.cpp",
    "sound/vermouth/midimod.c",
    "sound/vermouth/midinst.c",
    "sound/vermouth/midiout.c",
    "sound/vermouth/midtable.c",
    "sound/vermouth/midvoice.c",
    "trap/inttrap.c",
    "trap/steptrap.c",
    "vram/dispsync.c",
    "vram/makegrex.c",
    "vram/makegrph.c",
    "vram/maketext.c",
    "vram/maketgrp.c",
    "vram/palettes.c",
    "vram/scrndraw.c",
    "vram/scrnsave.c",
    "vram/sdraw.c",
    "vram/sdrawq16.c",
    "vram/videofilter.c",
    "vram/vram.c",
    "wab/cirrus_vga.c",
    "wab/wab.c",
    "wab/wab_rly.c",
    // core files that upstream lists only under its port source lists
    "codecnv/textcnv.c",
    "embed/vramhdl.c",
    "embed/vrammix.c",
    "sound/opl3.c",
    "sound/opna.c",
]
// END NP2A-UPSTREAM-SOURCES

// Upstream sources of the lists in this file that are compiled from a patched
// copy, Sources/NP2Core/patched/<path> (NP2Core98 reaches it through a
// symlink), instead of Vendor/NP2kai/<path>: the product of the patches in
// Patches/NP2kai, kept in step by Scripts/patch-upstream. They stay in the
// lists above and below, which say what is compiled. The PCI, GDC and
// IA-32 headers below take precedence over their upstream counterparts.
// BEGIN NP2A-PATCHED-SOURCES
let patchedSources: Set<String> = [
    "bios/bios.c",
    "bios/bios18.c",
    "bios/bios1a.c",
    "bios/bios1b.c",
    "bios/sxsibios.c",
    "cbus/atapicmd.c",
    "cbus/board118.c",
    "cbus/board26k.c",
    "cbus/board86.c",
    "cbus/boardlol.c",
    "cbus/boardmo.c",
    "cbus/boardpx.c",
    "cbus/boardso.c",
    "cbus/boardspb.c",
    "cbus/boardws.c",
    "cbus/boardx2.c",
    "cbus/cs4231io.c",
    "cbus/gpibio.c",
    "cbus/ideio.c",
    "cbus/mpu98ii.c",
    "cbus/pc9861k.c",
    "cbus/scsiio.c",
    "cbus/smpu98.c",
    "diskimage/cd/cdd_iso.c",
    "fdd/diskdrv.c",
    "fdd/newdisk.c",
    "fdd/sxsihdd.c",
    "font/font.c",
    "font/fontmake.c",
    "font/fontpc98.c",
    "generic/cmjasts.c",
    "generic/hostdrv.c",
    "generic/hostdrvnt.c",
    "generic/hostdrvwincompat.c",
    "i286c/cpumem.c",
    "i286c/i286c.c",
    "i286c/i286c_f6.c",
    "i286c/i286c_mn.c",
    "i286c/i286c_rp.c",
    "i286c/i286c_sf.c",
    "i286c/v30patch.c",
    "i386c/cpumem.c",
    "i386c/ia32/cpu.c",
    "i386c/ia32/cpu.h",
    "i386c/ia32/cpu_io.c",
    "i386c/ia32/cpu_mem.c",
    "i386c/ia32/ctrlxfer.c",
    "i386c/ia32/debug.c",
    "i386c/ia32/disasm.c",
    "i386c/ia32/exception.c",
    "i386c/ia32/groups.c",
    "i386c/ia32/ia32.c",
    "i386c/ia32/inst_table.c",
    "i386c/ia32/instructions/bit_byte.c",
    "i386c/ia32/instructions/ctrl_trans.c",
    "i386c/ia32/instructions/flag_ctrl.c",
    "i386c/ia32/instructions/fpu.c",
    "i386c/ia32/instructions/fpu/fpemul_softfloat3.cpp",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToExtF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalExtF80Sig.c",
    "i386c/ia32/instructions/misc_inst.c",
    "i386c/ia32/instructions/mmx/mmx.c",
    "i386c/ia32/instructions/seg_reg.c",
    "i386c/ia32/instructions/sse/sse.c",
    "i386c/ia32/instructions/sse2/sse2.c",
    "i386c/ia32/instructions/sse3/sse3.c",
    "i386c/ia32/instructions/sse4/sse4_1.c",
    "i386c/ia32/instructions/sse4/sse4_2.c",
    "i386c/ia32/instructions/sse4a/sse4a.c",
    "i386c/ia32/instructions/ssse3/ssse3.c",
    "i386c/ia32/instructions/string_inst.c",
    "i386c/ia32/instructions/system_inst.c",
    "i386c/ia32/interface.c",
    "i386c/ia32/paging.c",
    "i386c/ia32/resolve.c",
    "i386c/ia32/segments.c",
    "i386c/ia32/task.c",
    "io/artic.c",
    "io/gdc.c",
    "io/gdc_cmd.tbl",
    "io/gdc_pset.c",
    "io/gdc_sub.c",
    "io/gdc_sub.h",
    "io/iocore.c",
    "io/iocore.h",
    "io/mouseif.c",
    "io/np2sysp.c",
    "io/pcidev.c",
    "io/pcidev.h",
    "io/pegc.c",
    "io/pic.c",
    "io/pit.c",
    "io/printif.c",
    "io/upd4990.c",
    "mem/memvram.c",
    "nevent.c",
    "pccore.c",
    "sound/beepc.c",
    "sound/beepg.c",
    "sound/cs4231c.c",
    "sound/cs4231g.c",
    "sound/fmgen/fmgen_fmgen.cpp",
    "sound/fmgen/fmgen_psg.cpp",
    "sound/mamebsd/np2compatible.cpp",
    "sound/mamebsd/np2interop.cpp",
    "sound/opl3.c",
    "sound/oplgeng.c",
    "sound/opna.c",
    "sound/opntimer.c",
    "sound/sound.c",
    "sound/soundrom.c",
    "sound/tms3631c.c",
    "statsave.c",
    "vram/makegrex.c",
    "vram/makegrph.c",
    "vram/maketext.c",
    "vram/maketgrp.c",
    "vram/palettes.c",
    "vram/sdraw.c",
    "wab/cirrus_vga.c",
]
// END NP2A-PATCHED-SOURCES

/// The path of an upstream source in a core target's directory.
func corePath(_ source: String) -> String {
    (patchedSources.contains(source) ? "patched/" : "upstream/") + source
}

// Sources of the IA-32 core (NP2Core, PC-9821 mode): upstream's np21kai
// configuration, CMakeLists.txt NP2kai_ia32_sources.
// BEGIN NP2A-IA32-SOURCES
let ia32Sources: [String] = [
    "debugsub386.c",
    "i386c/cpucore.c",
    "i386c/cpumem.c",
    "i386c/ia32/cpu.c",
    "i386c/ia32/cpu_io.c",
    "i386c/ia32/cpu_mem.c",
    "i386c/ia32/ctrlxfer.c",
    "i386c/ia32/debug.c",
    "i386c/ia32/disasm.c",
    "i386c/ia32/exception.c",
    "i386c/ia32/groups.c",
    "i386c/ia32/ia32.c",
    "i386c/ia32/inst_table.c",
    "i386c/ia32/interface.c",
    "i386c/ia32/paging.c",
    "i386c/ia32/resolve.c",
    "i386c/ia32/segments.c",
    "i386c/ia32/task.c",
    "i386c/ia32/instructions/bin_arith.c",
    "i386c/ia32/instructions/bit_byte.c",
    "i386c/ia32/instructions/ctrl_trans.c",
    "i386c/ia32/instructions/data_trans.c",
    "i386c/ia32/instructions/dec_arith.c",
    "i386c/ia32/instructions/flag_ctrl.c",
    "i386c/ia32/instructions/fpu.c",
    "i386c/ia32/instructions/logic_arith.c",
    "i386c/ia32/instructions/misc_inst.c",
    "i386c/ia32/instructions/seg_reg.c",
    "i386c/ia32/instructions/shift_rotate.c",
    "i386c/ia32/instructions/string_inst.c",
    "i386c/ia32/instructions/system_inst.c",
    "i386c/ia32/instructions/fpu/fpdummy.c",
    "i386c/ia32/instructions/fpu/fpemul_softfloat3.cpp",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80M_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_i16.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/extF80_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_mulAdd.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128M_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_mulAdd.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f128_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_mulAdd.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f16_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_mulAdd.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f32_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_add.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_div.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_eq.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_eq_signaling.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_isSignalingNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_le.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_le_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_lt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_lt_quiet.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_mul.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_mulAdd.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_rem.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_roundToInt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_sqrt.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_sub.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_i32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_i32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_i64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_i64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_ui32.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_ui32_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_ui64.c",
    "i386c/ia32/instructions/fpu/softfloat3/f64_to_ui64_r_minMag.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/i32_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/i64_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_add128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_add256M.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_addMagsExtF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_addMagsF128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_addMagsF16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_addMagsF32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_addMagsF64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_approxRecip32_1.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_approxRecipSqrt32_1.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_approxRecipSqrt_1Ks.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_approxRecip_1Ks.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_commonNaNToExtF80UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_commonNaNToF128UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_commonNaNToF16UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_commonNaNToF32UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_commonNaNToF64UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_countLeadingZeros16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_countLeadingZeros32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_countLeadingZeros64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_countLeadingZeros8.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_eq128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_extF80UIToCommonNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_f128UIToCommonNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_f16UIToCommonNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_f32UIToCommonNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_f64UIToCommonNaN.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_le128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_lt128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mul128By32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mul128To256M.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mul64ByShifted32To128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mul64To128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mulAddF128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mulAddF16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mulAddF32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_mulAddF64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToExtF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToF128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToF16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToF32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normRoundPackToF64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalExtF80Sig.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalF128Sig.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalF16Sig.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalF32Sig.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_normSubnormalF64Sig.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_propagateNaNExtF80UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_propagateNaNF128UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_propagateNaNF16UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_propagateNaNF32UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_propagateNaNF64UI.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundPackToExtF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundPackToF128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundPackToF16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundPackToF32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundPackToF64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundToI16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundToI32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundToI64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundToUI32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_roundToUI64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam128Extra.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam256M.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shiftRightJam64Extra.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftLeft128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftRight128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftRightJam128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftRightJam128Extra.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftRightJam64.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_shortShiftRightJam64Extra.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_sub128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_sub256M.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_subMagsExtF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_subMagsF128.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_subMagsF16.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_subMagsF32.c",
    "i386c/ia32/instructions/fpu/softfloat3/s_subMagsF64.c",
    "i386c/ia32/instructions/fpu/softfloat3/softfloat_raiseFlags.c",
    "i386c/ia32/instructions/fpu/softfloat3/softfloat_state.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui32_to_f64.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_extF80.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_extF80M.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_f128.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_f128M.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_f16.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_f32.c",
    "i386c/ia32/instructions/fpu/softfloat3/ui64_to_f64.c",
    "i386c/ia32/instructions/mmx/3dnow.c",
    "i386c/ia32/instructions/mmx/mmx.c",
    "i386c/ia32/instructions/sse/sse.c",
    "i386c/ia32/instructions/sse2/sse2.c",
    "i386c/ia32/instructions/sse3/sse3.c",
    "i386c/ia32/instructions/ssse3/ssse3.c",
    "i386c/ia32/instructions/sse4/sse4_1.c",
    "i386c/ia32/instructions/sse4/sse4_2.c",
    "i386c/ia32/instructions/sse4a/sse4a.c",
]
// END NP2A-IA32-SOURCES

// Sources of the i286 core (NP2Core98, PC-9801 mode): upstream's np2kai
// configuration (CMake option BUILD_I286), CMakeLists.txt
// NP2kai_normal_sources.
// BEGIN NP2A-I286-SOURCES
let i286Sources: [String] = [
    "debugsub.c",
    "i286c/cpumem.c",
    "i286c/i286c.c",
    "i286c/i286c_0f.c",
    "i286c/i286c_8x.c",
    "i286c/i286c_ea.c",
    "i286c/i286c_f6.c",
    "i286c/i286c_fe.c",
    "i286c/i286c_mn.c",
    "i286c/i286c_rp.c",
    "i286c/i286c_sf.c",
    "i286c/v30patch.c",
]
// END NP2A-I286-SOURCES

// The two adapters include the pinned OPN and OPL declarations. np2_opl.cpp
// instantiates ymfm_opl.cpp with the NP2 retrigger behaviour.
// BEGIN NP2A-YMFM-SOURCES
let ymfmSources: [String] = [
    "ymfm/np2_ymfm.cpp",
    "ymfm/np2_opl.cpp",
    "ymfm/np2_ymfm_aux.cpp",
]
// END NP2A-YMFM-SOURCES

// fmgen sources, compiled only when withFmgen is true.
// BEGIN NP2A-FMGEN-SOURCES
let fmgenSources: [String] = [
    "sound/fmgen/fmgen_file.cpp",
    "sound/fmgen/fmgen_fmgen.cpp",
    "sound/fmgen/fmgen_fmgwrap.cpp",
    "sound/fmgen/fmgen_fmtimer.cpp",
    "sound/fmgen/fmgen_opm.cpp",
    "sound/fmgen/fmgen_opna.cpp",
    "sound/fmgen/fmgen_psg.cpp",
]
// END NP2A-FMGEN-SOURCES

// Sound Blaster 16 sources, compiled only when withSB16 is true.
// BEGIN NP2A-SB16-SOURCES
let sb16Sources: [String] = [
    "cbus/boardsb16.c",
    "cbus/ct1741io.c",
    "cbus/ct1745io.c",
    "sound/ct1741c.c",
    "sound/ct1741g.c",
]
// END NP2A-SB16-SOURCES

// Preprocessor defines of both core builds: upstream's
// NP2kai_common_definitions without SUPPORT_PNG (needs libpng), and the
// line-break define of its non-Windows builds (NP2kai_LinkBreak_definitions).
// BEGIN NP2A-DEFINES
let coreDefines: [String] = [
    "BIOS_IO_EMULATION",
    "OSLANG_UTF8",
    "SUPPORT_8BPP",
    "SUPPORT_16BPP",
    "SUPPORT_24BPP",
    "SUPPORT_32BPP",
    "SUPPORT_CL_GD5430",
    "SUPPORT_CRT15KHZ",
    "SUPPORT_FAST_MEMORYCHECK",
    "SUPPORT_GPIB",
    "SUPPORT_HRTIMER",
    "SUPPORT_KAI_IMAGES",
    "SUPPORT_LARGE_HDD",
    "SUPPORT_NORMALDISP",
    "SUPPORT_PC9861K",
    "SUPPORT_PX",
    "SUPPORT_RESUME",
    "SUPPORT_RS232C_FIFO",
    "SUPPORT_S98",
    "SUPPORT_EMU_SOUNDBIOS",
    "SUPPORT_YMFM_FIX",
    "SUPPORT_SCSI",
    "SUPPORT_HOSTDRV",
    "SUPPORT_FDDSNDDEV",
    "SUPPORT_SMPU98",
    "SUPPORT_SOFTKBD=0",
    "SUPPORT_STATSAVE=10",
    "SUPPORT_UTF8",
    "SUPPORT_V30EXT",
    "SUPPORT_V30ORIGINAL",
    "SUPPORT_VIDEOFILTER",
    "SUPPORT_VPCVHD",
    "SUPPORT_WAB",
    "USE_MAME",
    "USE_MAME_BSD",
    "VAEG_FIX",
    "VERMOUTH_LIB",
    // NP2A port
    "OSLINEBREAK_LF",
]
// END NP2A-DEFINES

// Defines of the IA-32 core only: upstream's NP2kai_ia32_definitions. The
// i286 core adds none: upstream's NP2kai_normal_definitions is empty, which
// Scripts/check-upstream-sources checks.
// BEGIN NP2A-IA32-DEFINES
let ia32Defines: [String] = [
    "CPUCORE_IA32",
    "NP2A_EGC_FILL",
    "NP2A_REP_PAGES",
    "NP2A_X87_MATH",
    "IA32_PAGING_EACHSIZE",
    "IA32_REBOOT_ON_PANIC",
    "SUPPORT_CRT31KHZ",
    "SUPPORT_PC9801_119",
    "SUPPORT_PC9821",
    "SUPPORT_IDEIO",
    "SUPPORT_LARGE_MEMORY",
    "SUPPORT_FPU_DOSBOX2_COMPATIBLE",
    "SUPPORT_PEGC",
    "SUPPORT_VGA_MODEX",
    "SUPPORT_GAMEPORT",
    "SUPPORT_IDEIO_48BIT",
    "SUPPORT_FPU_SOFTFLOAT3",
    "SUPPORT_PCI",
    "SUPPORT_PCI_ROM_WINDOW",
    "USE_FPU",
    "USE_MMX",
    "USE_3DNOW",
    "USE_SSE",
    "USE_SSE2",
    "USE_SSE3",
    "USE_SSSE3",
    "USE_SSE4_1",
    "USE_SSE4_2",
    "USE_SSE4A",
    "USE_TSC",
    "USE_FASTPAGING",
    "USE_VME",
    "SUPPORT_MEMDBG32",
]
// END NP2A-IA32-DEFINES

// Defines of builds with the Sound Blaster 16 emulation (the default).
// BEGIN NP2A-SB16-DEFINES
let sb16Defines: [String] = [
    "SUPPORT_SOUND_SB16",
]
// END NP2A-SB16-DEFINES

// BEGIN NP2A-FMGEN-DEFINES
let fmgenDefines: [String] = [
    "SUPPORT_FMGEN",
]
// END NP2A-FMGEN-DEFINES

// Defines of builds with MIDI output (the default). NP2A_MIDI is read only
// by the port layer, so Scripts/lib/lists.sh keeps it out of np2a_defines.
// BEGIN NP2A-MIDI-DEFINES
let midiDefines: [String] = [
    "NP2A_MIDI",
]
// END NP2A-MIDI-DEFINES

// BEGIN NP2A-RS-DEFINES
let rsDefines: [String] = [
    "NP2A_RS",
    "USE_CPU_EIPMASK",
]
// END NP2A-RS-DEFINES

// Header search paths of both core targets, relative to the target's
// directory (Sources/NP2Core, Sources/NP2Core98), followed by those of the
// core's CPU (CMakeLists.txt NP2kai_ia32_include_dirs and
// NP2kai_normal_include_dirs). The port's include directory comes first so
// that its compiler.h and port headers win over anything in the upstream
// tree.
// BEGIN NP2A-HEADER-PATHS
let coreHeaderPaths: [String] = [
    "port/include",
    "ymfm",
    "ymfm-src",
    "patched",
    "upstream",
]
// END NP2A-HEADER-PATHS

// BEGIN NP2A-IA32-HEADER-PATHS
let ia32HeaderPaths: [String] = [
    "patched/i386c",
    "upstream/i386c",
    "upstream/i386c/ia32",
]
// END NP2A-IA32-HEADER-PATHS

// BEGIN NP2A-I286-HEADER-PATHS
let i286HeaderPaths: [String] = [
    "upstream/i286c",
]
// END NP2A-I286-HEADER-PATHS

let defines = coreDefines + (withSB16 ? sb16Defines : []) + (withFmgen ? fmgenDefines : [])
    + (withMIDI ? midiDefines : [])
let headerPaths = coreHeaderPaths

/// One build of the core: upstream's np21kai (IA-32 CPU, PC-9821 mode) or
/// np2kai (i286 CPU, PC-9801 mode) configuration of the same sources.
struct CoreConfiguration {
    /// Value of NP2A_CORE_VARIANT.
    var variant: String
    /// The exported entry function (NP2A_CORE_ENTRY, NP2ACoreAPI.h).
    var entry: String
    var sources: [String]
    var defines: [String]
    var headerPaths: [String]
}

let ia32Core = CoreConfiguration(variant: "ia32", entry: "np2a_core_ia32",
                                 sources: ia32Sources, defines: ia32Defines, headerPaths: ia32HeaderPaths)
let i286Core = CoreConfiguration(variant: "i286", entry: "np2a_core_i286",
                                 sources: i286Sources, defines: [], headerPaths: i286HeaderPaths)

func splitDefine(_ define: String) -> (name: String, value: String?) {
    let parts = define.split(separator: "=", maxSplits: 1).map(String.init)
    return (parts[0], parts.count > 1 ? parts[1] : nil)
}

// Upstream sources are not edited to silence warnings (a patched copy differs
// from upstream's file by its patches only). Most of them include the port's
// compiler.h, which silences their warnings; these are the warnings of the
// few that do not (SoftFloat 3 and the head of fmgen_fmgen.cpp).
let silencedWarnings = [
    "shorten-64-to-32",
    "unknown-warning-option",
]

func coreCSettings(_ core: CoreConfiguration) -> [CSetting] {
    (headerPaths + core.headerPaths).map { .headerSearchPath($0) } +
    (defines + core.defines).map { let d = splitDefine($0); return .define(d.name, to: d.value) } +
    silencedWarnings.map { .disableWarning($0) }
}

func coreCXXSettings(_ core: CoreConfiguration) -> [CXXSetting] {
    (headerPaths + core.headerPaths).map { .headerSearchPath($0) } +
    (defines + core.defines).map { let d = splitDefine($0); return .define(d.name, to: d.value) } +
    silencedWarnings.map { .disableWarning($0) }
}

// Upstream's own submodules (Vendor/NP2kai/.gitmodules: the VST3 SDK and
// CMake modules) are not needed: NP2A compiles none of their files. A clone
// made with "git clone --recurse-submodules" checks them out inside the
// NP2Core target's directory, where SwiftPM would take the VST3 SDK's
// storyboards, asset catalogues and .lproj folders for resources of NP2Core
// (and bundle them), so the target excludes every path that file names.
// SwiftPM warns about an exclude that does not exist, so only the paths
// present are listed: an uninitialised submodule is an empty directory, and
// one without a commit in upstream's tree is absent.
let upstreamSubmodules: [String] = {
    let target = Context.packageDirectory + "/Sources/NP2Core/"
    guard let text = try? String(contentsOfFile: target + "upstream/.gitmodules", encoding: .utf8) else {
        return []
    }
    return text.split(whereSeparator: \.isNewline).compactMap { line -> String? in
        let parts = line.split(separator: "=", maxSplits: 1).map { $0.trimmingCharacters(in: .whitespaces) }
        guard parts.count == 2, parts[0] == "path", !parts[1].isEmpty else { return nil }
        return "upstream/" + parts[1]
    }
    .filter { FileManager.default.fileExists(atPath: target + $0) }
}()

if !FileManager.default.fileExists(atPath: Context.packageDirectory + "/Vendor/ymfm-fix/src/ymfm_opn.h") {
    fatalError("Run git submodule update --init Vendor/ymfm-fix before building either core.")
}

// NeiroKit is a git submodule. An uninitialised submodule is an empty
// directory, for which SwiftPM only reports that the manifest at
// Vendor/NeiroKit/Package.swift cannot be accessed; stop here instead with
// the two ways out.
if withMIDI && !FileManager.default.fileExists(atPath: Context.packageDirectory + "/Vendor/NeiroKit/Package.swift") {
    fatalError("""
        Vendor/NeiroKit is not checked out. Run "git submodule update --init Vendor/NeiroKit", \
        or build without MIDI output with NP2A_MIDI=0.
        """)
}

// NeiroKit's generated test SoundFont for the tests and np2a-headless, and
// the Swift condition NP2A_MIDI that tells them it is there.
let midiTestSupport: [Target.Dependency] = withMIDI ? [.product(name: "NeiroTestSupport", package: "NeiroKit")] : []
let midiSwiftSettings: [SwiftSetting] = withMIDI ? [.define("NP2A_MIDI")] : []

// The headers of NP2CoreAPI (NP2A.h, NP2ACoreAPI.h), relative to a target's
// directory under Sources. A system library target gives its importers a
// module but no header search path, so the C targets that include them name
// the directory; the cores include them as plain headers, compiled with
// their own defines (NP2A_IN_CORE).
let coreAPIHeaderPath = "../NP2CoreAPI/include"

// A core target: the common upstream sources plus those of the core's CPU,
// the optional fmgen and SB16 sources, and the port layer, with the core's
// defines and header paths. NP2A_CORE_ENTRY and NP2A_CORE_VARIANT name the
// entry that port/np2a_entry.c defines; NP2A_IN_CORE makes the functions of
// NP2A.h callable, which outside the cores are reached through the entry's
// function table only (NP2ACoreAPI.h, both in the NP2CoreAPI target).
//
// Every symbol but that entry is hidden (-fvisibility=hidden), and
// tentative definitions become ordinary ones (-fno-common): the build
// system links each C target into one relocatable object (clang++ -r),
// which turns hidden symbols into local ones, so the object exports only
// the entry and cannot clash with, or silently share state with, the other
// core (Scripts/check-core-isolation checks it). Without -fno-common,
// uninitialised globals such as np2cfg would stay common symbols, which the
// linker merges across objects. unsafeFlags are accepted because the
// package is used as a root or local package only.
func coreTarget(name: String, path: String, core: CoreConfiguration) -> Target {
    let rs = core.variant == "ia32" && withRS
    let cpuSources = rs ? core.sources.filter { $0 != "i386c/ia32/cpu.c" } : core.sources
    let entry: [CSetting] = [
        .headerSearchPath(coreAPIHeaderPath),
        .define("NP2A_CORE_ENTRY", to: core.entry),
        .define("NP2A_CORE_VARIANT", to: "\"\(core.variant)\""),
        .define("NP2A_IN_CORE"),
    ]
    let entryCXX: [CXXSetting] = [
        .headerSearchPath(coreAPIHeaderPath),
        .define("NP2A_CORE_ENTRY", to: core.entry),
        .define("NP2A_CORE_VARIANT", to: "\"\(core.variant)\""),
        .define("NP2A_IN_CORE"),
    ]
    let isolation: [CSetting] = [.unsafeFlags(["-fvisibility=hidden", "-fno-common"])]
    // Full LTO only for the experimental IA-32 release build. ThinLTO
    // diverged on x87 test 536. See Docs/RS/windows2000-performance.md.
    let rsOptions: [CSetting] = [
        .headerSearchPath("rs"),
        .unsafeFlags(["-O3", "-flto=full"], .when(configuration: .release)),
    ]
    let isolationCXX: [CXXSetting] = [
        .unsafeFlags(["-fvisibility=hidden", "-fvisibility-inlines-hidden", "-fno-common"]),
        // Inline the per-tick FM and SSG loops in Release. Keep the
        // deployment target's ISA and the normal floating-point rules.
        .unsafeFlags(["-O3"], .when(configuration: .release)),
    ]
    return .target(
        name: name,
        dependencies: withMIDI ? [.product(name: "NeiroCore", package: "NeiroKit")] : [],
        path: path,
        exclude: upstreamSubmodules,
        sources: (upstreamSources + cpuSources).map(corePath)
            + (rs ? ["rs"] : [])
            + ymfmSources
            + (withFmgen ? fmgenSources.map(corePath) : [])
            + (withSB16 ? sb16Sources.map(corePath) : [])
            + ["port"],
        publicHeadersPath: "include",
        cSettings: coreCSettings(core) + entry + isolation + (rs ? rsDefines.map { CSetting.define($0) } + rsOptions : []),
        cxxSettings: coreCXXSettings(core) + entryCXX + isolationCXX,
        linkerSettings: [
            .linkedFramework("CoreFoundation"),
            .linkedFramework("CoreGraphics"),
            .linkedFramework("CoreText"),
        ] + (rs ? [
            .linkedFramework("Hypervisor", .when(platforms: [.macOS])),
            .linkedFramework("Foundation"),
            .linkedFramework("Metal"),
        ] : [])
    )
}

let package = Package(
    name: "NP2A",
    platforms: [.macOS("27.3"), .iOS("27.3")],
    products: [
        .library(name: "NP2Kit", targets: ["NP2Kit"]),
        .executable(name: "np2a-headless", targets: ["np2a-headless"]),
    ],
    dependencies: withMIDI ? [.package(path: "Vendor/NeiroKit")] : [],
    targets: [
        // The interface of the cores, headers only: include/NP2A.h, the
        // facade, and include/NP2ACoreAPI.h, the function table each core's
        // entry returns (generated from NP2A.h by Scripts/gen-core-api). The
        // only C module NP2Kit calls the cores through. A system library
        // target (its module.modulemap names the two headers): the build
        // system wants an object file of every regular C target, and this
        // one has no source.
        .systemLibrary(name: "NP2CoreAPI", path: "Sources/NP2CoreAPI"),
        // The PC-9821 core: upstream NP2kai sources (through the upstream
        // symlink to Vendor/NP2kai, and the patched copies in patched/ for
        // NP2A-PATCHED-SOURCES) in the IA-32 configuration, plus the NP2A
        // port layer. Every symbol but np2a_core_ia32() is hidden; its
        // include directory holds an empty header.
        coreTarget(name: "NP2Core", path: "Sources/NP2Core", core: ia32Core),
        // The PC-9801 core: the same sources in the i286 configuration. The
        // directory holds only symlinks (upstream -> Vendor/NP2kai, port ->
        // ../NP2Core/port, patched -> ../NP2Core/patched) and an include
        // directory with an empty header.
        // Every symbol but np2a_core_i286() is hidden, so it links beside
        // NP2Core.
        coreTarget(name: "NP2Core98", path: "Sources/NP2Core98", core: i286Core),
        // The audio render callback, in C/Objective-C: it runs on the
        // real-time audio thread, where Swift is not supported (AVFAudio's
        // realtime-safe render block is unavailable to Swift). It holds the
        // active core (NP2AActiveCoreSet), the table the callback and
        // NP2Kit's instance-less calls use, and links no core itself.
        .target(
            name: "NP2AudioRender",
            dependencies: ["NP2CoreAPI"],
            path: "Sources/NP2AudioRender",
            publicHeadersPath: "include",
            cSettings: [.headerSearchPath(coreAPIHeaderPath)],
            linkerSettings: [
                .linkedFramework("AVFAudio"),
            ]
        ),
        // Cross-platform runtime: session and emulation thread, Metal
        // presentation, audio output, input, files.
        .target(
            name: "NP2Kit",
            dependencies: ["NP2CoreAPI", "NP2Core", "NP2Core98", "NP2AudioRender"],
            path: "Sources/NP2Kit",
            linkerSettings: [
                .linkedFramework("AVFAudio"),
                .linkedFramework("GameController"),
                .linkedFramework("Metal"),
                .linkedFramework("MetalKit"),
                .linkedFramework("QuartzCore"),
            ]
        ),
        // Headless command-line runner (macOS). With MIDI output it also
        // writes NeiroKit's generated test SoundFont (NeiroTestSupport,
        // which only this runner and the tests link, never the app).
        .executableTarget(
            name: "np2a-headless",
            dependencies: ["NP2Kit", "NP2AudioRender"] + midiTestSupport,
            path: "Sources/np2a-headless",
            swiftSettings: midiSwiftSettings
        ),
        .testTarget(
            name: "NP2KitTests",
            dependencies: ["NP2Kit"] + midiTestSupport,
            path: "Tests/NP2KitTests",
            swiftSettings: midiSwiftSettings
        ),
    ],
    cLanguageStandard: .gnu11,
    cxxLanguageStandard: .gnucxx17
)
