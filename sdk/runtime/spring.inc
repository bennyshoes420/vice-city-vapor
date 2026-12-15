; Hook springboards (sb.asm): each hook site jumps to a fixed entry here, written once per game and never changed.
; The entry counts the threads inside the hook's code and runs it only while the host has it enabled; the code returns
; to the entry's tail, which runs the game's own displaced instructions. So the host can replace a hook's code while
; the game runs: disable it, wait for its count to reach 0, rewrite it, enable it (host.c hook_update).
; FROZEN: changing anything here (addresses, layout, sb.asm) needs a game restart. Keep it that way.
; FruitBasket 0.2: all of phoned's code is in the top 8 KB of the code space (host.c CP_*): the free end of the game
; module at 0x801a0000, 0x805ae000..0x805b0000, not the eboot's padding other mods use (before: 0x9369b00..0x936bbc0).
SPRING  equ 0x805ae000       ; 4 entries of 0x40
SB_NT   equ SPRING+0x00
SB_LOAD equ SPRING+0x40
SB_EV   equ SPRING+0x80
SB_WK   equ SPRING+0xc0
SB_TAIL equ 0x18             ; an entry's tail: the hook's code jumps here when it is done
SBIN    equ CTL+0xee0        ; 4 x u32 threads inside hook i's code (nt, load, ev, wk)
SBEN    equ CTL+0xef0        ; 4 x u32 1 = run hook i's code (the host sets it; 0 = the game's own code only)
NT_BODY   equ 0x805ae200     ; the hooks' code (rewritten in place, so these never move): NT 0x770
NT_SVC    equ NT_BODY+0x768 ; jmp to NT's value / TREQ service (nt.asm), called by the always-on hook
G_BODY    equ 0x805aea00     ; the grid code NT calls (g.asm, G_MAX 0x640)
LOAD_BODY equ 0x805af100     ; LOAD_MAX 0x3c0 (the 0x40 before it stay zero)
EV_BODY   equ 0x805af500     ; LOAD + 0x400
WK_BODY   equ 0x805af600
; The always-on native-call hook (FruitBasket 0.2: added to a game that already has the four above, so it has its own
; springboard block and counters). FROZEN like the four: sb2.asm, SPRING2, SBIN2 / SBEN2, PP_BODY.
SPRING2 equ 0x805ae100       ; 1 entry of 0x40 (sb2.asm): GET_ENTITY_COORDS 0x6f5d2e0
SBIN2   equ CTL+0xe98        ; u32 threads inside the always-on hook's code
SBEN2   equ CTL+0xe9c        ; u32 1 = run it
PP_BODY equ 0x805af700       ; its code (pp.asm, up to 0x1c0 bytes); 0x805af8c0..0x805afa00: room to grow
FS_BODY equ 0x805afa00       ; game toasts / help text (fs.asm, up to 0x200 bytes), called by the always-on hook (written with it)
R_BODY  equ 0x805afc00       ; list rows (r.asm, up to 0x300 bytes), called by the always-on hook (written with it)
