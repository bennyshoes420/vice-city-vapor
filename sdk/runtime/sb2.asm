BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG SPRING2
%include "ctl.inc"
; The always-on hook's springboard (spring.inc: SPRING2), the same shape as sb.asm's entries.
; Frozen once installed. A previous host's PLAYER_PED_ID entry keeps its own return jump until the game restarts.
%include "spring.inc"
ORG SPRING2
pp:
    lock inc dword [SBIN2]
    cmp dword [SBEN2], 0
    je pp.tail
    jmp PP_BODY
    times SB_TAIL-($-pp) db 0xcc
pp.tail:
    lock dec dword [SBIN2]
    push rbp                     ; GET_ENTITY_COORDS 0x6f5d2e0: push rbp; mov rbp, rsp; push r15
    mov rbp, rsp
    push r15
    jmp 0x6f5d2e0+6
    times 0x40-($-pp) db 0xcc
