/* code, constants and data, each in pages of its own. the link is the first thing in the data */
ENTRY(_start)
/* or the game would call our operator new instead of its own */
VERSION { { local: *; }; }
PHDRS
{
    code PT_LOAD FLAGS(5);
    constants PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    dynamic PT_DYNAMIC;
}
SECTIONS
{
    . = 0;
    .text : { KEEP(*(.text.start)) *(.text .text.*) } :code
    .plt : { *(.plt .plt.*) } :code

    . = ALIGN(0x1000);
    .rodata : { KEEP(*(.rodata.module)) *(.rodata .rodata.*) } :constants
    .note.gnu.build-id : { HIDDEN(g_BuildIdStart = .); KEEP(*(.note.gnu.build-id)) HIDDEN(g_BuildIdEnd = .); } :constants
    .hash : { *(.hash) } :constants
    .dynsym : { *(.dynsym) } :constants
    .dynstr : { *(.dynstr) } :constants
    .rela.dyn : { *(.rela.dyn) } :constants
    .rela.plt : { *(.rela.plt) } :constants
    .eh_frame_hdr : { HIDDEN(g_EhStart = .); *(.eh_frame_hdr) HIDDEN(g_EhEnd = .); } :constants
    .eh_frame : { *(.eh_frame) } :constants

    . = ALIGN(0x1000);
    .data : { KEEP(*(.data.link)) *(.data .data.*) } :data
    /* ModuleInit calls these. with ld's name for them, the game's loader could do it a second time */
    .constructors : { HIDDEN(__init_array_start = .); KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*))) KEEP(*(.init_array)) HIDDEN(__init_array_end = .); } :data
    .got : { *(.got.plt) *(.got) } :data
    .dynamic : { *(.dynamic) } :data :dynamic

    . = ALIGN(0x1000);
    .bss : { HIDDEN(g_BssStart = .); *(.bss .bss.*) *(COMMON) . = ALIGN(8); HIDDEN(g_BssEnd = .); } :data

    /DISCARD/ : { *(.interp) *(.comment) }
}
