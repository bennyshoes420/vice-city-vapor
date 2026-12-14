BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG NT_BODY
%include "ctl.inc"
; Script-thread "model changed" hook. 0x71604f0 is the UI native that posts the changed-notice for a script
; model pointer (args[0]); some script calls it ~every frame. When the payload sets NFLAG, the cave also calls
; it for the pointers in NOTE[0..3] (consumed), through a fake native context.
SITE  equ 0x71604f0
NOTE  equ CTL+0xf00          ; 4 x u64 pointers
NFLAG equ CTL+0xf20          ; u32 set by the payload
NCNT  equ CTL+0xf24          ; u32 notices sent
GUARD equ CTL+0xf28          ; u32
OVPTR equ CTL+0xf30          ; u64 field pointer (0 = off)
OVVAL equ CTL+0xf38          ; u32 value
AREQ  equ CTL+0xf80          ; u32: 1 = allocate+register (cave: 2 busy, 3 done, 4 failed)
ATYPE equ CTL+0xf88          ; u64 type pointer
ANAME equ CTL+0xf90          ; u32 model name hash
NFN   equ CTL+0xf94          ; u32 notice function (0 = 0x71604f0)
AOBJ  equ CTL+0xf98          ; u64 the new object (as allocated; it may move later)
AHEAP equ CTL+0xfa0          ; u64 [[fs:0]-0x198] (heap context: handle table at +0x15a0)
AHIDX equ CTL+0xfac          ; u32 index of our own permanent handle-table reference
AZERO equ CTL+0xfa8          ; u32 bytes to zero from obj+8 (payload decides)
HSLOT equ CTL+0x1070          ; {u32 handle, u32 owner} filled by 0x41b2e60 (payload zeroes it first)
TXT   equ CTL+0x140          ; 4 x 0x80 UTF-8 buffers, one per TDST entry (the file table ends at 0x140)
TREQ  equ CTL+0x500          ; u32: 1 = build a RawText from TXT[k] for every TDST[k] != 0 (cave: 2 busy, 0 done)
TDST  equ CTL+0x520          ; 4 x u32 target: object << 16 | field offset (0 = none)
TDIAG equ CTL+0x508          ; u64: last RawText built (diagnostic)
RAWTY equ 0xeab69a0          ; RawText script type (static)
AFIN  equ CTL+0x1078          ; u64 finalizer chosen by 0x139ff70 (diagnostic; inside TCOPY's unused tail)
TCOPY equ CTL+0x1000          ; AREQ 5: 0x80 bytes of the type object copied here (AREQ -> 6)
AINIT equ CTL+0xfb0          ; 2 x {u64 offset (0 = none), u64 value} written before registering
; the values (host.c values_sync): the host keeps the latest of every value here; the cave applies what changed
; (VS2 != VDONE) on its next run, whatever the host is doing. The host writes VS1, then VDATA, then VS2 (separate
; writes); a copy is whole when VS2 (read first) equals VS1 (read last).
VS1   equ CTL+0x420          ; u32 seq: the host starts a write
VS2   equ CTL+0x424          ; u32 seq: the host finished it
VDONE equ CTL+0x428          ; u32 (cave) the seq applied in full
VLOCK equ CTL+0x42c          ; u32 (cave) 1 while applying (the notices re-enter this code)
VDATA equ CTL+0x440          ; {u32 mask (slots to apply), u32 gen (changed: apply every slot again), 14 x u32 value}
VAPP  equ CTL+0x480          ; 14 x u32 (cave) the value each slot last got
VGENA equ CTL+0x4b8          ; u32 (cave) the gen applied
AENT  equ CTL+0xfd8          ; u64 address of the object's handle-table entry (payload finds it)
AIDX  equ CTL+0xf2c          ; u32 next ring slot
ARING equ CTL+0xf40          ; 8 x u64: args[0] of recent calls (diagnostic)
ASEL  equ CTL+0x1058          ; u32 object for AREQ 1/8: 0 = model 0 (HSLOT/AENT), 1 = model 1 (HSLOT2/AENT2), 2/3 grid item/box,
                             ; 4/5/6 = models 2/3/4 (MSLOT/MENT, MENT4), 7/8 = models 5/6 (MSLOT5, MENT4 + 8 / + 0x10)
AENT2 equ CTL+0x1060          ; u64 model 1's handle-table entry
HSLOT2 equ CTL+0x1068         ; {u32 handle, u32 owner} of model 1
GREQ  equ CTL+0x700          ; u32 1 = append our app-grid entry whenever the list is the game's 14 (payload arms it)
GCNT  equ CTL+0x704          ; u32 appends done
GOBJ  equ CTL+0x708          ; u64 UiHomeScreenApp object (learned by the walker; validated on every use)
GOFF  equ CTL+0x710          ; u64 offset of _homeScreenDynamicAppList from the object
GHTY  equ CTL+0x718          ; u64 UiHomeScreenApp type
GLTY  equ CTL+0x720          ; u64 list type
GENT3 equ CTL+0x728          ; u64 our item's handle-table entry
GENT4 equ CTL+0x730          ; u64 our box's handle-table entry
GITY  equ CTL+0x738          ; u64 item type
GBTY  equ CTL+0x740          ; u64 box (element) type
GLAST equ CTL+0x748          ; u32 app id the game's list ends with (Settings)
GDIAG equ CTL+0x74c          ; u32 how far the last check got
gappend equ G_BODY        ; grid cave (g.asm)
HSLOT3 equ CTL+0x750         ; {u32 handle, u32 owner} of our item (ASEL 2); HSLOT4 at +8: our box (ASEL 3)
MENT  equ CTL+0x3d0          ; 2 x u64 handle-table entries of models 2, 3 (the card's)
MSLOT equ CTL+0x3e0          ; 3 x {u32 handle, u32 owner} of models 2, 3, 4 (ASEL 4, 5, 6)
MENT4 equ CTL+0x3f8          ; u64 handle-table entry of model 4 (the page model); models 5, 6 (PhoneExt, PhoneExt2) at +8, +0x10
MSLOT5 equ CTL+0x410         ; 2 x {u32 handle, u32 owner} of models 5, 6 (ASEL 7, 8)
; native call (an app's request, e.g. pedswap): the cave calls handler NCFN(ctx) on the script thread with NCARGC
; 8-byte argument slots NCARGS; the result in NCRET. NCREQ: 1 = call (cave: 2 busy, 3 done). In the free gap after WENT.
NCREQ  equ CTL+0xe40         ; u32
NCARGC equ CTL+0xe44         ; u32
NCFN   equ CTL+0xe48         ; u64 handler
NCRET  equ CTL+0xe50         ; 3 x u64 (a vector: 3 slots)
NCARGS equ CTL+0x650         ; 16 x u64 (in the free gap after LRING, to CTL+0x6d0); CTL+0xe68.. is unused
NCCTX  equ CTL+0xea8         ; 0x30: {args, ret, u32 argc, u32 0, 3 x u64 0}
NCDONE equ CTL+0xed8         ; u32 calls done
%include "spring.inc"       ; entered from SB_NT, which counts the threads inside: done -> its tail
ORG NT_BODY
    push rax
    push rcx
    mov rax, [rdi]
    mov rax, [rax]
    mov ecx, 1
    lock xadd dword [AIDX], ecx
    and ecx, 7
    push rdx
    lea rdx, [ARING]             ; (CTL is RIP-relative: no index register with it, ctl.inc)
    mov [rdx+rcx*8], rax
    pop rdx
    cmp rax, [OVPTR]             ; override: the payload's value goes into this field right before the
    jne .noov                    ; script's own per-frame notice for it
    mov ecx, [OVVAL]
    mov [rax], ecx
.noov:
    pop rcx
    pop rax
    cmp dword [GREQ], 1
    jne .nog
    call gappend
.nog:
    cmp dword [NCREQ], 1
    je .ncall
    cmp dword [AREQ], 1
    je .alloc
    cmp dword [AREQ], 5
    je .tread
    cmp dword [AREQ], 8
    je .pub
    mov r11d, [VS2]              ; (r11: scratch at the native's entry)
    cmp r11d, [VDONE]
    jne .svc
    cmp dword [TREQ], 1
    je .svc
    cmp dword [NFLAG], 0
    jne .work
.orig:
    jmp SB_NT+SB_TAIL            ; (the springboard's tail runs the site's own instructions)
.work:
    push rdi
    push rsi
    push rdx
    push rcx
    push r8
    push r9
    push r10
    push r11
    push rax                     ; 9 pushes: rsp 16-aligned
    xor eax, eax
    mov ecx, 1
    lock cmpxchg dword [GUARD], ecx
    jnz .out
    mov dword [NFLAG], 0
    xor eax, eax
    xchg rax, [NOTE]
    call one
    xor eax, eax
    xchg rax, [NOTE+8]
    call one
    xor eax, eax
    xchg rax, [NOTE+16]
    call one
    xor eax, eax
    xchg rax, [NOTE+24]
    call one
    mov dword [GUARD], 0
.out:
    pop rax
    pop r11
    pop r10
    pop r9
    pop r8
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    jmp .orig
.tread:                          ; copy the type object's first 0x80 bytes (the payload can't read that region)
    call save
    mov eax, 5
    mov ecx, 7
    lock cmpxchg dword [AREQ], ecx
    jnz .aout
    mov rsi, [ATYPE]
    test rsi, rsi                 ; no class (phoned dropped it: the game reloaded the phone): fail, don't fault
    jz .afail
    lea rdi, [TCOPY]
    mov ecx, 0x80
    rep movsb
    mov dword [AREQ], 6
    jmp .aout
.alloc:
    call save
    mov eax, 1
    mov ecx, 2
    lock cmpxchg dword [AREQ], ecx
    jnz .aout
    cmp qword [ATYPE], 0          ; no class (phoned dropped it: the game reloaded the phone): fail, don't fault
    je .afail
    sub rsp, 0x10                 ; the game's own sequence (0x138f96b): resolve finalizer + owner
    mov rdi, [ATYPE]              ; from the type's flags at +0x6c via 0x139ff70(type, &fin, &prog)
    mov rsi, rsp
    lea rdx, [rsp+8]
    mov rax, 0x139ff70
    call rax
    mov rsi, [rsp]
    add rsp, 0x10
    mov [AFIN], rsi               ; diagnostic
    mov rdi, [ATYPE]
    mov rax, 0x139a650           ; new script object of type rdi
    call rax
    test rax, rax
    jz .afail
    mov r12, rax
    mov rax, [ATYPE]
    test byte [rax+0x6d], 0x40    ; native-backed type: run its constructor like the game, never zero
    jz .noctor
    lea rdi, [r12+8]
    call [rax+0x90]
    jmp .nozero
.noctor:
    mov rax, [ATYPE]
    test byte [rax+0x6d], 0x20
    jnz .nozero
    mov ecx, [AZERO]
    test ecx, ecx
    jz .nozero
    lea rdi, [r12+8]
    xor eax, eax
    rep stosb
.nozero:
    mov rcx, [AINIT]
    test rcx, rcx
    jz .i2
    mov rax, [AINIT+8]
    mov [r12+rcx], rax
.i2:
    mov rcx, [AINIT+16]
    test rcx, rcx
    jz .reg
    mov rax, [AINIT+24]
    mov [r12+rcx], rax
.reg:
    mov eax, [ASEL]              ; slot: 0 HSLOT, 1 HSLOT2, 2/3 HSLOT3/HSLOT4
    lea rbx, [HSLOT]
    test eax, eax
    jz .rsl
    lea rbx, [HSLOT2]
    cmp eax, 1
    je .rsl
    lea rbx, [HSLOT3-16]
    lea rbx, [rbx+rax*8]
    cmp eax, 4
    jb .rsl
    lea rbx, [MSLOT-32]
    lea rbx, [rbx+rax*8]
    cmp eax, 7
    jb .rsl
    lea rbx, [MSLOT5-56]
    lea rbx, [rbx+rax*8]
.rsl:
    mov rdi, rbx                 ; strong GC root, the game's way: 0x41b2e60(&slot{u32 handle, u32 owner}, obj)
    mov rsi, r12                 ; -> handle table 2 (heap+0x1620): scanned + forwarded by every GC, never cleared
    mov rax, 0x41b2e60           ; (table 0, used before, is weak: the GC cleared our entry)
    call rax
    mov eax, [rbx]
    shr eax, 4
    and eax, 0xffff
    mov [AHIDX], eax             ; slot in table 2
    cmp dword [ANAME], 0         ; name 0: allocate only (publish later with AREQ 8)
    je .noreg
    call publish
.noreg:
    mov [AOBJ], r12
    mov rax, [fs:0]
    mov rax, [rax-0x198]
    mov [AHEAP], rax
    mov dword [AREQ], 3
    jmp .aout
.pub:                            ; publish the object (current address from our handle entry) under ANAME
    call save
    mov eax, 8
    mov ecx, 10
    lock cmpxchg dword [AREQ], ecx
    jnz .aout
    mov ecx, [ASEL]
    cmp ecx, 4                   ; ASEL 4..8 -> models 2..6
    jb .pubc
    sub ecx, 2
.pubc:
    call cur
    jne .pubx
    call publish
.pubx:
    mov dword [AREQ], 9
    jmp .aout
.svc:
    sub rsp, 8                   ; (service is entered like any call: rsp 8 mod 16)
    call service
    add rsp, 8
    jmp .orig
..@tsvc:                            ; RawText fields, the game's way: 0x40179e0(&tmp, utf8) / 0x13ac190(&tmp) for "",
    call save                    ; store + card mark, then the field notice (rawset)
    mov eax, 1
    mov ecx, 2
    lock cmpxchg dword [TREQ], ecx
    jnz .tout
    xor ebx, ebx
.tnext:
    lea rdx, [TDST]
    mov edx, [rdx+rbx*4]
    test edx, edx
    jz .tskip
    push rbx
    push rbx                     ; (2 pushes: rsp keeps its alignment for rawset)
    mov eax, ebx
    shl eax, 7
    lea rsi, [TXT]
    add rsi, rax
    call rawset
    pop rbx
    pop rbx
.tskip:
    inc ebx
    cmp ebx, 4
    jb .tnext
    mov dword [TREQ], 0
.tout:
    call restore
    ret

.ncall:
    call save
    mov eax, 1
    mov ecx, 2
    lock cmpxchg dword [NCREQ], ecx
    jnz .aout
    lea rax, [NCARGS]            ; (addresses above 2 GB: not as a 32-bit immediate)
    mov [NCCTX], rax
    lea rax, [NCRET]
    mov [NCCTX+8], rax
    mov eax, [NCARGC]
    mov [NCCTX+0x10], eax
    xor eax, eax
    mov [NCCTX+0x14], eax
    mov [NCCTX+0x18], rax
    mov [NCCTX+0x20], rax
    mov [NCCTX+0x28], rax
    lea rdi, [NCCTX]
    mov rax, [NCFN]
    call rax
    lock inc dword [NCDONE]
    mov dword [NCREQ], 3
    jmp .aout
.afail:
    mov dword [AREQ], 4
.aout:
    call restore
    jmp .orig
; save/restore: everything a C call may clobber + rbx/r12, keeping rsp 16-aligned for calls made in between
save:
    pop r11                      ; return address
    push rdi
    push rsi
    push rdx
    push rcx
    push r8
    push r9
    push r10
    push rax
    push rbx
    push r12
    push r11                     ; (scratch slot, keeps the count even: 11 pushes)
    push r11
    ret
restore:
    pop r11
    add rsp, 8
    pop r12
    pop rbx
    pop rax
    pop r10
    pop r9
    pop r8
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    push r11
    ret
notice:                          ; rax = field pointer: the script's per-frame notice native (or NFN)
    sub rsp, 0x48
    mov [rsp+0x30], rax
    lea rcx, [rsp+0x30]
    mov [rsp], rcx
    xor ecx, ecx
    mov [rsp+8], rcx
    mov [rsp+0x18], rcx
    mov [rsp+0x20], rcx
    mov dword [rsp+0x10], 1
    mov dword [rsp+0x14], 0
    mov rdi, rsp
    mov eax, [NFN]
    test eax, eax
    jnz .nf
    mov eax, 0x71604f0
.nf:
    call rax
    lock inc dword [NCNT]
    add rsp, 0x48
    ret
one:                             ; rax = model pointer (0 = none)
    test rax, rax
    jz .r
    sub rsp, 0x48
    mov [rsp+0x30], rax          ; args[0]
    lea rcx, [rsp+0x30]
    mov [rsp], rcx               ; ctx: args
    xor ecx, ecx
    mov [rsp+8], rcx
    mov [rsp+0x10], rcx          ; count 0 (>= 0: the native only tests the sign)
    mov dword [rsp+0x10], 1
    mov [rsp+0x18], rcx
    mov [rsp+0x20], rcx
    mov rdi, rsp
    mov rax, 0x71617c0           ; UI native "field changed" (message kind 1); 0x71604f0 itself is not a change notice
    call rax
    lock inc dword [NCNT]
    add rsp, 0x48
.r:
    ret
publish:                         ; r12 = object: native 0x7161ad0 {name, object}
    sub rsp, 0x48
    mov eax, [ANAME]
    mov [rsp+0x20], rax          ; args[0] name hash
    mov [rsp+0x28], r12          ; args[1] object
    lea rax, [rsp+0x20]
    mov [rsp], rax
    xor eax, eax
    mov [rsp+8], rax
    mov [rsp+0x18], rax
    mov dword [rsp+0x10], 2
    mov dword [rsp+0x14], 0
    mov rdi, rsp
    mov rax, 0x7160b50           ; UI native: register a binding ROOT {name hash, object} (39a0550 -> provider, no overwrite)
    call rax
    add rsp, 0x48
    ret

rawset:                          ; rsi = utf8, edx = field offset from the object; uses rbx/r12 (saved by save)
    push rdx                     ; entry rsp = 8 mod 16: offset, tmp slot, pad -> calls below are 16-byte aligned
    push 0
    sub rsp, 8
    lea rdi, [rsp+8]             ; &tmp
    cmp byte [rsi], 0
    jne .rs_str
    mov rax, 0x13ac190           ; empty RawText
    call rax
    jmp .rs_got
.rs_str:
    mov rax, 0x40179e0           ; RawText from a C string
    call rax
.rs_got:
    add rsp, 8
    pop rbx                      ; tmp (the new RawText)
    pop rdx                      ; object << 16 | field offset
    mov [TDIAG], rbx
    test rbx, rbx
    jz .rs_x
    mov rax, RAWTY
    cmp [rbx], rax               ; must be a RawText
    jne .rs_x
    mov ecx, edx
    shr ecx, 16
    and edx, 0xffff
    call cur                     ; the model's CURRENT address (it can move during the allocation above)
    jne .rs_x
    lea rdi, [r12+rdx]           ; dst
    mov [rdi], rbx
    mov rax, [0xebc5210]         ; write barrier: value in the nursery -> mark the card of dst
    cmp rbx, rax
    jb .rs_nb
    add rax, 0x1fffff
    cmp rbx, rax
    ja .rs_nb
    mov rax, rdi
    sub rax, [0xebc5280]
    jb .rs_nb
    cmp rax, 0x1000000
    jae .rs_nb
    shr rax, 9
    add rax, [0xebc5290]
    mov byte [rax], 1
.rs_nb:
    mov rax, rdi
    call notice
.rs_x:
    ret

cur:                             ; ecx = model 0..6 -> r12 = its current address; ZF = 1 when it is a live
    mov rax, [AENT]              ; script-heap object of our type (the GC keeps the handle entry up to date)
    test ecx, ecx
    jz .c1
    mov rax, [AENT2]
    cmp ecx, 1
    je .c1
    cmp ecx, 4
    jb .c23
    cmp ecx, 6
    ja .cbad
    lea rax, [MENT4-32]          ; models 4..6
    mov rax, [rax+rcx*8]
    jmp .c1
.c23:
    lea rax, [MENT-16]
    mov rax, [rax+rcx*8]
.c1:
    test rax, rax
    jz .cbad
    mov r12, [rax]
    bt r12, 56
    jnc .cbad
    shl r12, 8
    shr r12, 8
    mov rax, r12
    shr rax, 32
    cmp rax, 0xf0
    jne .cbad
    mov rax, [r12]
    cmp rax, [ATYPE]
    ret
.cbad:
    or eax, 1                    ; ZF = 0
    ret

service:                         ; NT_SVC (also the always-on hook's, pp.asm): changed values and a waiting TREQ, served
    sub rsp, 8                   ; now (rsp 8 mod 16 at entry; keeps every register but r11 and the flags)
    mov r11d, [VS2]
    cmp r11d, [VDONE]
    je .s2
    call vsvc
.s2:
    cmp dword [TREQ], 1
    jne .s3
    call ..@tsvc
.s3:
    add rsp, 8
    ret
vsvc:                            ; apply the slots whose value changed (or all, for a new gen); VDONE once all went in
    call save                    ; (a slot whose model isn't live is tried again on the next run)
    xor eax, eax
    mov ecx, 1
    lock cmpxchg dword [VLOCK], ecx
    jnz .vout
    push r13
    push r14
    lea r14, [VAPP]              ; r14 = VAPP all along (cur and notice keep it)
    sub rsp, 0x40                ; the copy: mask, gen, 14 values (rsp stays 16-aligned)
    mov r13d, [VS2]
    lea rsi, [VDATA]
    mov rdi, rsp
    mov ecx, 16
    rep movsd
    cmp r13d, [VS1]
    jne .vfree                   ; the host is writing: next run
    cmp r13d, [VDONE]
    je .vfree
    mov eax, [rsp+4]
    cmp eax, [VGENA]
    je .vgo
    xor ebx, ebx                 ; a new gen: every slot differs from what it last got
.vg:
    mov eax, [rsp+8+rbx*4]
    not eax
    mov [r14+rbx*4], eax
    inc ebx
    cmp ebx, 14
    jb .vg
    mov eax, [rsp+4]
    mov [VGENA], eax
.vgo:
    xor ebx, ebx                 ; (mask bit 31, never a slot: set when a slot didn't go in)
.vl:
    bt dword [rsp], ebx
    jnc .vn
    mov eax, [rsp+8+rbx*4]
    cmp eax, [r14+rbx*4]
    je .vn
    mov ecx, ebx                 ; slot i: model i / 2, field 0x08 (even) or 0x18 (odd)
    shr ecx, 1
    call cur
    jne .vmiss
    mov edx, ebx
    and edx, 1
    shl edx, 4
    add edx, 8
    mov eax, [rsp+8+rbx*4]       ; (zero-extended: the field is 8 bytes)
    mov [r12+rdx], rax
    lea rax, [r12+rdx]
    call notice
    mov eax, [rsp+8+rbx*4]
    mov [r14+rbx*4], eax
    jmp .vn
.vmiss:
    bts dword [rsp], 31
.vn:
    inc ebx
    cmp ebx, 14
    jb .vl
    bt dword [rsp], 31
    jc .vfree
    mov [VDONE], r13d
.vfree:
    add rsp, 0x40
    pop r14
    pop r13
    and dword [VLOCK], 0
.vout:
    call restore
    ret
    times (NT_SVC - NT_BODY) - ($ - $$) db 0xcc
    jmp service                  ; NT_SVC (spring.inc)
