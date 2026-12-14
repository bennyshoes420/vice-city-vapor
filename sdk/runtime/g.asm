BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG G_BODY
%include "ctl.inc"
; App-grid entries: called from the notify cave (nt.asm) on the script thread while GREQ = 1. When
; UiHomeScreenApp._homeScreenDynamicAppList is fresh from the game (it is rebuilt on every phone open), or it
; already has ours and the host changed them (GGEN != GDONE: an install / uninstall while the phone is open), sets
; our GN boxes (GTAB: handle entries of {item, box} per app). The list's data array has room for 16; when that is not
; enough, a bigger one is made with the game's own array allocator (0x139aa30: new array(element type, length)), the
; game's boxes are copied over and the list switched to it (all stores with the GC write barrier).
GREQ  equ CTL+0x700
GCNT  equ CTL+0x704
GOBJ  equ CTL+0x708
GOFF  equ CTL+0x710
GHTY  equ CTL+0x718
GLTY  equ CTL+0x720
GITY  equ CTL+0x738
GBTY  equ CTL+0x740
GLAST equ CTL+0x748
GDIAG equ CTL+0x74c
GTAB  equ CTL+0x340          ; 8 x {u64 item handle entry, u64 box handle entry}
GN    equ CTL+0x3c0          ; u32 entries in GTAB (0..8)
GROWN equ CTL+0x3c4          ; u32 arrays grown (diagnostic)
GGEN  equ CTL+0x3c8          ; u32 the host's GTAB / GN generation
GDONE equ CTL+0x3cc          ; u32 the generation the list has
NEWARR equ 0x139aa30
GIN   equ CTL+0x768          ; u32 1 while gappend runs: its notice can bring the script back into it (no nesting)
GGAME equ CTL+0x764          ; u32 the game's own apps at the start of the list (before the first of ours)
GFOFF equ CTL+0x514          ; u32 (host) UiHomeScreenApp._focusedIndex's offset in GOBJ (+8 applied; 0: none): after
                             ; ours go in, its notice makes the game focus its list again (the new items dropped it to
                             ; the card, the old highlight left on the top-left icon)
GWANT equ CTL+0x76c          ; u32 (host) the game's own apps a fresh list has once the game is done building it: ours
                             ; go in only then (0: any). A later phone open found the list with 1 of 14 and put ours
                             ; second, the game's own after them; the host lowers it when a list stays short (the story)
NEW_LEN   equ 32
; home screen pages (host.c pages_*): the values of our page models (PhoneHome, PhoneTiles0..3: objects of the
; hint-widget class, two 8-byte ints at +8 / +0x18), applied when the host's generation PGREQ isn't PGDONE yet
PGREQ  equ CTL+0x770         ; u32 the host's generation
PGDONE equ CTL+0x774         ; u32 the generation applied in full
PGTY   equ CTL+0x778         ; u64 the objects' class (each is checked against it before a write)
PGENT  equ CTL+0x780         ; 5 x u64 handle-table entries (0: no object, skipped)
PGVAL  equ CTL+0x7a8         ; 10 x u32: value 2i -> object i +8, 2i + 1 -> +0x18 (to 0x7d0)
PG_NVAL equ 10
%include "ntsyms.inc"
%include "spring.inc"
ORG G_BODY
; The game's own apps change through the story (and differ per character): they are the list's entries before the
; first of ours. Ours are told by their item's id: 0x1000..0x1fff, given by the host (the game's ids are name hashes).
gappend:
    sub rsp, 8
    call save
    push r13
    push r14                     ; (2 pushes: rsp stays 16-aligned for calls)
    cmp dword [GIN], 0
    jne .gnest                   ; called again from our own notice: the outer run is finishing
    mov dword [GIN], 1
    call pgsvc                   ; (inside GIN: its notices can bring the script back in here)
    mov dword [GDIAG], 1
    mov r13d, [GN]
    cmp r13d, 8
    ja .gx
    call gcheck                  ; rdx = list, rsi = data
    jne .gx
    call gscan                   ; r10d = where ours start (the count: none of ours)
    test r10d, r10d
    jz .gx                       ; (no game apps first: not a list we know)
    cmp r10d, [rdx+0x10]
    jne .ours                    ; ours are in it already
    cmp r10d, [GWANT]
    jb .gx                       ; a fresh list the game is still filling: ours go in after its own
    mov [GGAME], r10d
    jmp .apply                   ; a fresh list: all of it is the game's
.ours:
    mov [GGAME], r10d
    mov eax, [GGEN]
    cmp eax, [GDONE]
    je .gx                       ; ours already, unchanged
    call oursonly                ; everything after the game's must be ours (never overwrite one of the game's own)
    jne .gx
.apply:
    mov eax, [GGEN]
    mov [GDONE], eax
    test r13d, r13d
    jz .count                    ; none (left): the game's own again
    mov dword [GDIAG], 2
    mov eax, [GGAME]
    add eax, r13d
    cmp eax, NEW_LEN
    ja .gx                       ; no room even in a grown array
    cmp [rsi+8], eax             ; array length
    jae .room
    mov rdi, [rsi+0x20]          ; element type
    mov esi, NEW_LEN
    mov rax, NEWARR
    call rax
    test rax, rax
    jz .gx
    mov r14, rax
    call gcheck                  ; the allocation may have moved things: check it all again
    jne .gx
    mov rax, [GBTY]
    cmp [r14+0x20], rax
    jne .gx
    cmp dword [r14+8], NEW_LEN
    jne .gx
    xor r8d, r8d
.copy:
    cmp r8d, [GGAME]
    jae .copied
    mov rax, [rsi+0x28+r8*8]
    lea rdi, [r14+0x28+r8*8]
    call bstore
    inc r8d
    jmp .copy
.copied:
    lea rdi, [rdx+8]
    mov rax, r14
    call bstore                  ; list -> new data
    mov rsi, r14
    lock inc dword [GROWN]
    mov dword [GDIAG], 3
.room:
    xor r8d, r8d
.app:
    mov r9, r8
    shl r9, 4
    lea rax, [GTAB]
    add r9, rax                  ; r9 -> GTAB[r8] (CTL is RIP-relative: no index register with it)
    mov rax, [r9]
    mov rcx, [GITY]
    call hobj
    jne .gx                      ; (slots past count are not read by the game)
    mov rbx, r12                 ; our item
    mov rax, [r9+8]
    mov rcx, [GBTY]
    call hobj
    jne .gx                      ; r12 = our box
    lea rdi, [r12+8]
    mov rax, rbx
    call bstore                  ; box -> item
    mov edi, [GGAME]
    add edi, r8d
    lea rdi, [rsi+0x28+rdi*8]
    mov rax, r12
    call bstore                  ; list slot GGAME + k -> box
    inc r8d
    cmp r8d, r13d
    jb .app
.count:
    mov eax, [GGAME]
    add eax, r13d
    test r13d, r13d
    jnz .setc
    cmp [rdx+0x10], eax
    je .gx                       ; none of ours and none to take out: no change, no notice (a notice would bring us back)
.setc:
    mov [rdx+0x10], eax          ; count
    lock inc dword [GCNT]
    mov dword [GDIAG], 4
    mov rbx, [GOBJ]
    mov rcx, [GOFF]
    lea rax, [rbx+rcx]
    call notice                  ; the list field changed
    mov ecx, [GFOFF]
    test ecx, ecx
    jz .gx
    mov rbx, [GOBJ]
    lea rax, [rbx+rcx]
    call notice                  ; and the focused index: the game's own setFocus runs again
.gx:
    mov dword [GIN], 0
.gnest:
    pop r14
    pop r13
    call restore
    add rsp, 8
    ret

pgsvc:                           ; the page values: write the ones that differ (+ notice); uses rax, rcx, rdx, r12, r13, r14
    sub rsp, 8                   ; (called from gappend at a 16-aligned rsp: notice wants one again)
    mov eax, [PGREQ]
    cmp eax, [PGDONE]
    je .px
    mov r14d, eax                ; the generation being applied
    xor r13d, r13d               ; value 0..PG_NVAL-1
.pn:
    mov ecx, r13d
    shr ecx, 1
    lea rax, [PGENT]
    mov rax, [rax+rcx*8]
    test rax, rax
    jz .pnext                    ; (no object: nothing to write)
    mov rcx, [PGTY]
    call hobj                    ; r12 = the object, live and of our class
    jne .pmiss
    mov edx, r13d
    and edx, 1
    shl edx, 4
    add edx, 8                   ; +8 / +0x18
    lea rax, [PGVAL]
    mov eax, [rax+r13*4]         ; (zero-extended: the field is 8 bytes)
    cmp [r12+rdx], rax
    je .pnext
    mov [r12+rdx], rax           ; an int: no write barrier
    lea rax, [r12+rdx]
    call notice
    jmp .pnext
.pmiss:
    mov r14d, [PGDONE]           ; not all in: the generation stays pending (the next run tries again)
.pnext:
    inc r13d
    cmp r13d, PG_NVAL
    jb .pn
    mov [PGDONE], r14d
.px:
    add rsp, 8
    ret

gcheck:                          ; -> rdx = list, rsi = data (ZF = 1) when the list is the home screen's; uses rax, rcx, rbx
    mov rbx, [GOBJ]
    mov rax, rbx
    shr rax, 32
    cmp rax, 0xf0
    jne .bad
    mov rax, [GHTY]
    cmp [rbx], rax               ; still the UiHomeScreenApp object
    jne .bad
    mov rcx, [GOFF]
    mov rdx, [rbx+rcx]           ; list object {type, data, u32 count, u32}
    mov rax, rdx
    shr rax, 32
    cmp rax, 0xf0
    jne .bad
    mov rax, [GLTY]
    cmp [rdx], rax
    jne .bad
    mov eax, [rdx+0x10]
    test eax, eax
    jz .bad                      ; (empty: being built)
    cmp eax, NEW_LEN
    ja .bad
    mov rsi, [rdx+8]             ; data {array class, u32 length, ..., element type at +0x20, elements from +0x28}
    mov rax, rsi
    shr rax, 32
    cmp rax, 0xf0
    jne .bad
    mov rax, [GBTY]
    cmp [rsi+0x20], rax
    jne .bad
    mov eax, [rdx+0x10]
    cmp [rsi+8], eax
    jb .bad
    cmp eax, eax
    ret
.bad:
    or eax, 1
    ret
oursonly:                        ; ZF = 1 when every list slot from GGAME to the count is one of ours
    mov r10d, [GGAME]            ; rdx = list, rsi = data; uses rax, rcx, r10
.onext:
    cmp r10d, [rdx+0x10]
    jae .oyes
    mov rax, [rsi+0x28+r10*8]
    call ourbox
    jne .ono
    inc r10d
    jmp .onext
.ono:
    or eax, 1
    ret
.oyes:
    xor eax, eax
    ret
gscan:                           ; -> r10d = index of the first of our entries (the count when none); uses rax, rcx, r10
    xor r10d, r10d
.snext:
    cmp r10d, [rdx+0x10]
    jae .sdone
    mov rax, [rsi+0x28+r10*8]
    call ourbox
    je .sdone
    inc r10d
    jmp .snext
.sdone:
    ret
ourbox:                          ; rax = box -> ZF = 1 when its item is one of ours (id 0x1000..0x1fff); uses rax, rcx
    mov rcx, rax
    shr rcx, 32
    cmp rcx, 0xf0
    jne .bno
    mov rax, [rax+8]
    mov rcx, rax
    shr rcx, 32
    cmp rcx, 0xf0
    jne .bno
    mov eax, [rax+8]
    sub eax, 0x1000
    cmp eax, 0x1000
    jae .bno
    cmp eax, eax
    ret
.bno:
    or ecx, 1
    ret
hobj:                            ; rax = handle entry, rcx = type -> r12 = live object of that type (ZF = 1)
    test rax, rax
    jz .hb
    mov r12, [rax]
    bt r12, 56
    jnc .hb
    shl r12, 8
    shr r12, 8
    mov rax, r12
    shr rax, 32
    cmp rax, 0xf0
    jne .hb
    cmp [r12], rcx
    ret
.hb:
    or eax, 1
    ret
bstore:                          ; [rdi] = rax with the game's write barrier (card mark for a nursery value); uses rcx
    mov [rdi], rax
    mov rcx, [0xebc5210]
    cmp rax, rcx
    jb .bx
    add rcx, 0x1fffff
    cmp rax, rcx
    ja .bx
    mov rcx, rdi
    sub rcx, [0xebc5280]
    jb .bx
    cmp rcx, 0x1000000
    jae .bx
    shr rcx, 9
    add rcx, [0xebc5290]
    mov byte [rcx], 1
.bx:
    ret
