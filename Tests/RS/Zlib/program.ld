/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
ENTRY(start)
SECTIONS {
    . = 0x30000;
    .text : { KEEP(*(.entry)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    . = ALIGN(16);
    __zero = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) }
    __end = .;
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) *(.llvm_addrsig) }
}
ASSERT(start == 0x30000, "wrong entry")
ASSERT(__end <= 0x9f000, "zlib workspace overlaps PC-98 devices")
