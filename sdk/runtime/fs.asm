BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG FS_BODY
%include "ctl.inc"
; Game toasts and help text (FruitBasket 0.2.9): one feed item per request, built as the game's own natives build it.
; Called by the always-on hook (pp.asm) while FREQ = 1. The game's script path (native 0xDEC439A6D9502CAB, handler
; 0x7152980 -> 0x25cc710; help: 0x808D0C83BECE7ACE, 0x71528a0 -> 0x25cc430) allocates the item with the game's operator
; new (0x46b700, the thread's allocator), runs the feed item's base constructor (0x25cb260: no script class -> no field
; lookups, but it reads one qword at rdx), then the toast's / help's own part (0x25cc8a5.., 0x25cb1c4..), copies the
; texts with the game's string assign (0x25fe9b0: strlen, game heap, copy) and posts it: FEED_POST(mgr, channel, item)
; (0x25cc510). The feed owns the item from there (a refused or overflowing one is deleted by the feed: the item's
; deleting destructor frees both strings). Nothing here is a script object: no GC, no RawText, no notice.
; Fail safe: the manager pointer (0xc71f9c0) must be the one phoned checked (FMGR) and the kind 12 or 4, else nothing
; is allocated (FBAD). phoned checks every address here against the game first (host.c "game toasts").
FREQ  equ CTL+0x1800         ; u32 1 = post one item (cave: 2 busy, 0 done)
FKIND equ CTL+0x1804         ; u32 12 toast (ToastFeed), 4 help text (HelpFeed)
FRES  equ CTL+0x1808         ; u32 (cave) FEED_POST's answer: the item's id, 0 refused (or FBAD)
FDONE equ CTL+0x180c         ; u32 (cave) requests done
FBAD  equ CTL+0x1814         ; u32 (cave) requests refused here (manager not FMGR, bad kind, no memory)
FMGR  equ CTL+0x1818         ; u64 the feed manager phoned checked (the static object at 0xb38e960 in 01.002.001)
FDUR  equ CTL+0x1820         ; u32 float: seconds on screen (+0x44; -1 stays)
FCAT  equ CTL+0x1824         ; u32 toast category (+0x2c; Toast_FeedCat_General 0x33104e7c)
FPIC  equ CTL+0x1828         ; u64 toast +0x50 IconTiledTextureId (a game picture key), 0 none
FTXD  equ CTL+0x1830         ; u64 toast +0x58 IconTXD (the dictionary key), 0 none
FTXN  equ CTL+0x1838         ; u32 toast +0x60 IconTXN (the texture joaat), 0 none
FTXT  equ CTL+0x1900         ; 2 x 0x100 UTF-8, NUL-terminated: title (help: the text), body; empty: no string
FMGRP equ 0xc71f9c0          ; the game's pointer to the feed manager (native path)
%include "ntsyms.inc"        ; save, restore (nt.asm)
%include "spring.inc"
ORG FS_BODY
fsvc:                        ; entered like a call (rsp 8 mod 16); keeps every register but r10 / r11 / flags
    call save                ; (rsp 0 mod 16 after it)
    mov eax, 1
    mov ecx, 2
    lock cmpxchg dword [FREQ], ecx
    jnz .out
    push r13
    push r14
    push 0                   ; [rsp]: the readable zero qword the base constructor reads (its *rdx)
    push 0                   ; (4 pushes: rsp stays 16-aligned)
    xor r14d, r14d           ; r14d = the answer (0: refused)
    mov rax, [FMGRP]
    test rax, rax
    jz .bad
    cmp rax, [FMGR]
    jne .bad
    mov ecx, [FKIND]
    mov edi, 0xc0            ; toast item size
    cmp ecx, 12
    je .new
    mov edi, 0x58            ; help item size
    cmp ecx, 4
    jne .bad
.new:
    mov eax, 0x46b700        ; game operator new
    call rax
    test rax, rax
    jz .bad
    mov r13, rax
    mov rdi, r13
    mov esi, [FKIND]         ; the channel (stored at +0x40)
    mov rdx, rsp
    xor ecx, ecx             ; no script class: every field lookup skipped
    mov eax, 0x25cb260       ; the feed item's base constructor
    call rax
    mov eax, [FCAT]
    mov [r13+0x2c], eax
    mov eax, [FDUR]
    mov [r13+0x44], eax
    cmp dword [FKIND], 4
    je .help
    mov eax, 0xa4fb3d0       ; toast (0x25cc8a5..0x25cc903)
    mov [r13], rax
    mov eax, 0xa4e36d0
    mov [r13+0x10], rax
    lea rdi, [r13+0x50]      ; +0x50..+0xc0 zero (image, title / description hashes and strings, deep link)
    xor eax, eax
    mov ecx, 14
    rep stosq
    mov rax, [FPIC]
    mov [r13+0x50], rax
    mov rax, [FTXD]
    mov [r13+0x58], rax
    mov eax, [FTXN]
    mov [r13+0x60], eax
    mov byte [r13+0x7d], 1
    mov qword [r13+0x80], 0x0fffffff
    mov dword [r13+0x84], 0x40400000   ; +0x84 the icon wait's clock (vtable +0x60, 0x3768970) at 3.0 s, its limit: shown at once
                             ; (the game waits up to 3 s for a streamed icon; ours is in the gallery, which that check never sees as ready)
    lea rdi, [r13+0x90]      ; TitleRaw
    lea rsi, [FTXT]
    call .str
    lea rdi, [r13+0xa0]      ; DescriptionRaw
    lea rsi, [FTXT+0x100]
    call .str
    mov esi, 12
    jmp .post
.help:
    mov eax, 0xa4e5e90       ; help text (0x25cb1c4..0x25cb1e8)
    mov [r13], rax
    mov eax, 0xa4e5d70
    mov [r13+0x10], rax
    mov dword [r13+0x4c], 0
    mov qword [r13+0x50], 0
    lea rdi, [r13+0x50]      ; BodyRaw
    lea rsi, [FTXT]
    call .str
    mov esi, 4
.post:
    mov [r13+0x40], esi      ; (as the natives do after the constructor)
    mov rdi, [FMGRP]
    mov rdx, r13
    mov eax, 0x25cc510       ; FEED_POST: the feed owns the item now
    call rax
    mov r14d, eax
    jmp .done
.bad:
    lock inc dword [FBAD]
.done:
    mov [FRES], r14d
    add rsp, 16
    pop r14
    pop r13
    lock inc dword [FDONE]
    mov dword [FREQ], 0
.out:
    call restore
    ret
.str:                        ; rdi = the item's char* field, rsi = a text buffer: an empty text leaves the field 0
    cmp byte [rsi], 0
    je .none
    sub rsp, 8               ; (entered at rsp 8 mod 16: the call below enters at 8 mod 16 too)
    mov eax, 0x25fe9b0       ; the game's string assign (strlen, game heap, copy)
    call rax
    add rsp, 8
.none:
    ret
