; The control block (CTL): RAM shared by phoned and the caves. It sits in the free end of libSceNpCppWebApi.prx's data
; mapping (the module whose code end holds our code space, spring.inc): the module's RW segment ends at +0x59d860 and
; its 16 KB page at +0x5a0000, so 0x8073d860..0x80740000 is mapped, writable and outside anything the module has.
; (Before 0.2.3 it was at 0xE7C2000 in the eboot's bss, which is the game's own table of 4-float values: issue #8.)
; Above 2 GB, so the caves reach it RIP-relative: CTL is written from the file's start ($$), so DEFAULT REL makes every
; [CTL+...] relative; game addresses stay plain numbers (absolute). Include after THIS_ORG is defined.
CTL_VA  equ 0x8073e000       ; 0x1080 bytes, to 0x8073f080
CTL     equ $$ + (CTL_VA - THIS_ORG)
