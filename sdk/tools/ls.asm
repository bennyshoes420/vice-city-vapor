BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG 0x936b2c0
%include "ctl.inc"
; UI-thread listener dispatch 0x1d90620: at 0x1d9072c `mov rax,[rdi]; vmovaps [rbp-0x40],xmm0; call [rax+0x50]`
; (rdi = listener, rsi = published object). Logs {vtable, object} before and {2, result} after each call so a
; crash inside a listener leaves an unmatched entry. Only rax/r11 are touched before the call (not arguments).
SITE  equ 0x1d9072c
LCNT  equ CTL+0xe40           ; u32 entries written
LRING equ CTL+0xe48           ; 8 x 16 bytes
ATYPE equ CTL+0xf88           ; our model's type: only calls with our object are logged
ORG 0x936b2c0
    mov rax, [rdi]
    mov r11, [rsi]
    cmp r11, [ATYPE]
    je .log
    vmovaps [rbp-0x40], xmm0
    call [rax+0x50]
    jmp SITE+11
.log:
    mov r11d, 1
    lock xadd [LCNT], r11d
    and r11d, 7
    shl r11d, 4
    add r11, LRING
    mov [r11], rax
    mov [r11+8], rsi
    vmovaps [rbp-0x40], xmm0
    call [rax+0x50]
    mov r11d, 1
    lock xadd [LCNT], r11d
    and r11d, 7
    shl r11d, 4
    add r11, LRING
    mov qword [r11], 2
    mov [r11+8], rax
    jmp SITE+11
