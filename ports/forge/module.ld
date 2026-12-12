/* ARM32 NRO shared library. The plugin loader calls the exported callbacks.
 * Build a 0x80-byte NRO header space and describe the MOD0 offsets here,
 * avoiding startup code, OS dependencies and a separate assembler step. */
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(nro_start)
PHDRS {
    code PT_LOAD FLAGS(5);
    constants PT_LOAD FLAGS(4);
    writable PT_LOAD FLAGS(6);
    metadata PT_DYNAMIC;
}
SECTIONS {
    . = 0;
    .text : {
        HIDDEN(nro_start = .);
        LONG(0) LONG(mod0 - nro_start)
        FILL(0x00000000)
        . = 0x80;
        *(.text .text.*)
    } :code
    .plt : { *(.plt .plt.*) } :code
    . = ALIGN(0x1000);
    .rodata : {
        HIDDEN(mod0 = .);
        LONG(0x30444f4d) LONG(ADDR(.dynamic) - mod0)
        LONG(ADDR(.bss) - mod0) LONG(ADDR(.bss) + SIZEOF(.bss) - mod0)
        LONG(0) LONG(0) LONG(ADDR(.bss) - mod0)
        *(.rodata .rodata.*)
    } :constants
    .hash : { *(.hash) } :constants
    .dynsym : { *(.dynsym) } :constants
    .dynstr : { *(.dynstr) } :constants
    .rel.dyn : { *(.rel.dyn) } :constants
    .rel.plt : { *(.rel.plt) } :constants
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) } :writable
    .got : { *(.got .got.*) } :writable
    .dynamic : { *(.dynamic) } :writable :metadata
    . = ALIGN(0x1000);
    .bss (NOLOAD) : {
        /* Module runtime storage used by the Forge loader. */
        . += 0xd0;
        *(.bss .bss.* COMMON)
        . = ALIGN(0x1000);
    } :writable
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .eh_frame* .note* .comment .ARM.attributes) }
}
