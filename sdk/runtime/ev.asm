BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG EV_BODY
%include "ctl.inc"
SITE equ 0x33ae110           ; post UI script event (mgr, esi channel, rdx -> {u32 kind, u32 id, u32 param, u32, u32})
EIDX equ CTL+0x800
EENT equ CTL+0x840           ; 64 x 16 bytes {channel, kind, param, id}
%include "spring.inc"       ; entered from SB_EV: done -> its tail
ORG EV_BODY
    push rax
    push rcx
    push r8
    mov ecx, 1
    lock xadd dword [EIDX], ecx
    and ecx, 63
    shl ecx, 4
    lea r8, [EENT]
    add r8, rcx
    mov [r8], esi
    mov eax, [rdx]
    mov [r8+4], eax
    mov eax, [rdx+8]
    mov [r8+8], eax
    mov eax, [rdx+4]
    mov [r8+12], eax
    pop r8
    pop rcx
    pop rax
    jmp SB_EV+SB_TAIL
