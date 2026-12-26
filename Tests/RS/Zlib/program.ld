/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
ENTRY(start)
SECTIONS {
    base = DEFINED(ENTRY_ADDR) ? ENTRY_ADDR : 0x30000;
    . = base;
    .text : { KEEP(*(.entry)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    . = ALIGN(16);
    __zero = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) }
    __end = .;
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) *(.llvm_addrsig) }
}
ASSERT(start == base, "wrong entry")
ASSERT(__end - (base & 0xffc00000) <= 0x9f000, "zlib workspace overlaps PC-98 devices")
