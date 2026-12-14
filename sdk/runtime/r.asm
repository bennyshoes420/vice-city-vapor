BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG R_BODY
%include "ctl.inc"
; List rows (ui.list_view): writes into the row models (PhoneRow0..31, PhoneList: objects of the models' hint-widget
; class, made and named by phoned through the notify cave's AREQ, like the grid's objects). Called by the always-on hook
; (pp.asm) while RREQ = 1, on a game script thread: each RDST entry is one field of one row object, an int (+8, +0x18:
; the value) or a RawText (+0x10, +0x20: built from RTXT[value], as nt.asm rawset), stored with the GC's card mark for a
; new RawText and followed by the field's change notice. An entry whose object isn't live (or isn't of the models'
; class, ATYPE) is skipped and counted in RMISS: phoned sends it again. Keeps every register but r10 / r11 / flags.
; The row block is past the CTL_N part of the control block (ctl.inc: the mapping is free to 0x80740000).
RREQ  equ CTL+0x1100         ; u32 1 = apply RDST (cave: 2 busy, 0 done)
RDONE equ CTL+0x1104         ; u32 (cave) requests applied
RMISS equ CTL+0x1108         ; u32 (cave) entries skipped (object not live)
RDST  equ CTL+0x1110         ; 16 x {u32 object << 16 | field offset (0 = none), u32 int value / RTXT buffer}
RENT  equ CTL+0x1190         ; 33 x u64 handle-table entries: rows 0..31, the list model 32
RTXT  equ CTL+0x1300         ; 8 x 0x80 UTF-8 (a long text runs on into the next buffers: read to its NUL)
PGENT equ CTL+0x780          ; (g.asm) the home screen pages' 5 objects: objects NROW..NROW+4 here (page 2's icon names)
ATYPE equ CTL+0xf88          ; (nt.asm) the models' class
RAWTY equ 0xeab69a0          ; RawText script type (static; nt.asm)
NROW  equ 33
%include "ntsyms.inc"        ; save, restore, notice (nt.asm)
%include "spring.inc"
ORG R_BODY
rsvc:                        ; entered like a call (rsp 8 mod 16)
    call save                ; (rsp 0 mod 16 after it)
    mov eax, 1
    mov ecx, 2
    lock cmpxchg dword [RREQ], ecx
    jnz .out
    push r13
    push r14                 ; (2 pushes: rsp stays 16-aligned)
    xor r13d, r13d           ; r13 = entry
.next:
    lea rax, [RDST]
    mov edx, [rax+r13*8]
    test edx, edx
    jz .skip
    mov r14d, [rax+r13*8+4]
    mov ecx, edx
    shr ecx, 16              ; object
    and edx, 0xffff          ; field: 8 / 0x18 int, 0x10 / 0x20 RawText
    mov eax, edx
    and eax, 7
    jnz .miss
    test edx, edx
    jz .miss
    cmp edx, 0x20
    ja .miss
    call rcur
    jne .miss
    test edx, 8
    jz .text
    lea rdi, [r12+rdx]       ; an int (zero-extended: the field is 8 bytes, as nt.asm vsvc)
    mov eax, r14d
    mov [rdi], rax
    mov rax, rdi
    call notice
    jmp .skip
.text:
    cmp r14d, 8
    jae .miss
    mov eax, r14d
    shl eax, 7
    lea rsi, [RTXT]
    add rsi, rax
    mov r14d, edx            ; (the field, from here on)
    push 0                   ; tmp
    push 0                   ; (pad: rsp stays 16-aligned)
    lea rdi, [rsp+8]         ; &tmp
    cmp byte [rsi], 0
    jne .str
    mov eax, 0x13ac190       ; empty RawText
    call rax
    jmp .got
.str:
    mov eax, 0x40179e0       ; RawText from a C string
    call rax
.got:
    pop rbx
    pop rbx                  ; tmp: the new RawText
    test rbx, rbx
    jz .miss
    mov rax, RAWTY
    cmp [rbx], rax
    jne .miss
    lea rax, [RDST]          ; the object's CURRENT address (it can move during the allocation above)
    mov ecx, [rax+r13*8]
    shr ecx, 16
    call rcur
    jne .miss
    lea rdi, [r12+r14]
    mov [rdi], rbx
    mov rax, [0xebc5210]     ; write barrier (nt.asm rawset): value in the nursery -> mark the card of dst
    cmp rbx, rax
    jb .nb
    add rax, 0x1fffff
    cmp rbx, rax
    ja .nb
    mov rax, rdi
    sub rax, [0xebc5280]
    jb .nb
    cmp rax, 0x1000000
    jae .nb
    shr rax, 9
    add rax, [0xebc5290]
    mov byte [rax], 1
.nb:
    mov rax, rdi
    call notice
    jmp .skip
.miss:
    lock inc dword [RMISS]
.skip:
    inc r13d
    cmp r13d, 16
    jb .next
    pop r14
    pop r13
    lock inc dword [RDONE]
    mov dword [RREQ], 0
.out:
    call restore
    ret
rcur:                        ; ecx = row object -> r12 = its current address; ZF = 1 when it is a live script-heap
    lea rax, [RENT]          ; object of the models' class (the GC keeps the handle entry up to date; nt.asm cur)
    cmp ecx, NROW
    jb .ent
    sub ecx, NROW            ; NROW + i: the pages' object i (PGENT)
    cmp ecx, 5
    jae .bad
    lea rax, [PGENT]
.ent:
    mov rax, [rax+rcx*8]
    test rax, rax
    jz .bad
    mov r12, [rax]
    bt r12, 56
    jnc .bad
    shl r12, 8
    shr r12, 8
    mov rax, r12
    shr rax, 32
    cmp rax, 0xf0
    jne .bad
    mov rax, [r12]
    test rax, rax
    jz .bad
    cmp rax, [ATYPE]
    ret
.bad:
    or eax, 1                ; ZF = 0
    ret
