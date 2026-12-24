// the game's loader finds everything else from here
.section .text.start, "ax"
.global _start
.hidden _start
_start:
    b .
    .word g_Module - _start
    // games don't start if there is anything else here
    .skip 24
    // never runs. kaihen's module imports this too
    adrp x0, :got:_ZN2nn2sm10InitializeEv
    ldr x0, [x0, :got_lo12:_ZN2nn2sm10InitializeEv]
    bl _ZN2nn2sm10InitializeEv
.weak _ZN2nn2sm10InitializeEv

.section .rodata.module, "a"
.balign 4
g_Module:
    .ascii "MOD0"
    .word _DYNAMIC - g_Module
    .word g_BssStart - g_Module
    .word g_BssEnd - g_Module
    .word g_EhStart - g_Module
    .word g_EhEnd - g_Module
    .word g_ModuleObject - g_Module
