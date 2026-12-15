BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG LOAD_BODY
%include "ctl.inc"
; Load-time file swap for parse-meta-from-memory 0x209de30 (rdi ctx, rsi data, edx size, rcx name|0, r8 out).
; The game opens the buffer as a "memory:$%p,%d,%d" stream and never frees or keeps it.
; A table entry finds its file by a name the file holds (the needle: a string at BUF + needle, e.g. the screen's own
; element name). Then rsi/edx point at the entry's file in BUF (allocated once through operator new on the first call
; after ALLOC is set): an app screen as the host wrote it (edit 0), or a framework file the host made from the original
; being loaded (edit 1): the cave posts the original (state 4) and waits, bounded, while the host runs the file's edit
; program on it (runtime/edit.c) and answers 1 (made: swap) or 2 (failed: the game keeps its own file).
SITE   equ 0x209de30
NEWF   equ 0x46b700
CTL    equ CTL+0x000
READY  equ CTL+0x00         ; u32 1 = BUF filled
CALLS  equ CTL+0x04
BUF    equ CTL+0x08         ; u64
ALLOC  equ CTL+0x10         ; u32 bytes to allocate
CLAIM  equ CTL+0x14         ; u32 allocation claimed
NTAB   equ CTL+0x18         ; u32 entries
WAITS  equ CTL+0x1c         ; u32 spin-waits that ended without READY
TAB    equ CTL+0x40         ; entries 0x40 (host.c tab_entry):
;   +0 u32 needle length (0: matches nothing)  +4 u32 nsize  +8 u64 off (the file in BUF)  +0x10 u64 needle (in BUF)
;   +0x18 u32 edit  +0x1c u32 requests  +0x20 u32 state (edit: 0 to make, 1 made, 2 failed, 4 waiting for the host)
;   +0x24 u32 the original's size  +0x28 u32 waits that timed out  +0x30 u32 hits  +0x38 u64 the original
LIDX   equ CTL+0x540        ; u32 loads recorded (diagnostics: which file each load is)
LRING  equ CTL+0x550        ; 8 x 0x20 {u32 size, u32 0, head[16], tail[8]} (entry = LIDX & 7)
%include "spring.inc"       ; entered from SB_LOAD: done -> its tail
ORG LOAD_BODY
    push rax
    push rcx
    push r8
    push r9
    push r10
    push r11
    push rdi
    push rbx
    push r12                     ; 9 pushes: rsp is 16-aligned at the call below (entry 8 + 9 * 8, + 2 * 8)
    lock inc dword [CALLS]
    mov rax, [BUF]
    test rax, rax
    jnz .have
    mov edi, [ALLOC]
    test edi, edi
    jz .out
    xor eax, eax
    mov ecx, 1
    lock cmpxchg [CLAIM], ecx
    jnz .out
    push rsi
    push rdx
    mov edi, [ALLOC]
    mov rax, NEWF
    call rax
    pop rdx
    pop rsi
    mov [BUF], rax
    jmp .out
.have:
    mov ecx, 1                   ; record the load: size, first 16 and last 8 bytes
    lock xadd [LIDX], ecx
    and ecx, 7
    shl ecx, 5
    lea r8, [LRING]
    add r8, rcx
    mov [r8], edx
    mov r9, [rsi]
    mov [r8+8], r9
    mov r9, [rsi+8]
    mov [r8+0x10], r9
    mov r10d, edx
    add r10, rsi
    mov r9, [r10-8]
    mov [r8+0x18], r9
    cmp edx, 4                   ; RBF0 files only
    jb .out
    cmp dword [rsi], 0x30464252
    jne .out
    mov ecx, [NTAB]
    lea r8, [TAB]
.loop:
    test ecx, ecx
    jz .out
    mov r10d, [r8]               ; the needle: r9, r10d bytes
    test r10d, r10d
    jz .next
    cmp r10d, edx
    ja .next
    mov r9, [BUF]
    add r9, [r8+0x10]
    push rcx
    push rsi
    push rdx
    mov rdi, rsi                 ; rdi: where the needle may start, up to r11
    lea r11, [rsi+rdx]
    sub r11, r10
    movzx eax, byte [r9]
.scan:
    cmp rdi, r11
    ja .nf
    cmp al, [rdi]
    jne .adv
    push rdi
    mov rsi, r9
    mov rcx, r10
    repe cmpsb
    pop rdi
    je .found
.adv:
    inc rdi
    jmp .scan
.nf:
    pop rdx
    pop rsi
    pop rcx
    jmp .next
.found:
    pop rdx
    pop rsi
    pop rcx
    mov r11d, 0x8000000          ; while the payload is still filling BUF: wait (bounded)
.wait:
    cmp dword [READY], 1
    je .ready
    pause
    dec r11d
    jnz .wait
    lock inc dword [WAITS]
    jmp .out
.ready:
    cmp dword [r8+0x18], 0       ; an app screen: as it is
    je .swap
    mov r11d, 0x4000000          ; the host's answer: wait (bounded)
.state:
    mov eax, [r8+0x20]
    cmp eax, 1
    je .swap
    cmp eax, 2
    je .next                     ; the program didn't fit this file: the game keeps its own
    cmp eax, 4
    je .spin                     ; another load's request: its answer serves this one too
    test eax, eax
    jnz .next
    mov [r8+0x38], rsi           ; post the original
    mov [r8+0x24], edx
    lock inc dword [r8+0x1c]
    xor eax, eax
    mov r9d, 4
    lock cmpxchg [r8+0x20], r9d
    jnz .state
.spin:
    cmp dword [r8+0x20], 4
    jne .state
    pause
    dec r11d
    jnz .spin
    mov eax, 4                   ; no answer in time: withdraw the request (the host checks it before using the copy)
    xor r9d, r9d
    lock cmpxchg [r8+0x20], r9d
    lock inc dword [r8+0x28]
    jmp .next
.swap:
    lock inc dword [r8+0x30]
    mov rsi, [BUF]
    add rsi, [r8+8]
    mov edx, [r8+4]
    jmp .out
.next:
    add r8, 0x40
    dec ecx
    jmp .loop
.out:
    pop r12
    pop rbx
    pop rdi
    pop r11
    pop r10
    pop r9
    pop r8
    pop rcx
    pop rax
    jmp SB_LOAD+SB_TAIL
