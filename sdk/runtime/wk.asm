BITS 64
DEFAULT REL                  ; [CTL+...] RIP-relative (ctl.inc); plain game addresses stay absolute
%define THIS_ORG WK_BODY
%include "ctl.inc"
; Binding path walker 0x25ca0e0, at the point a member was found (0x25ca33c): r12 = object, rdx = member slot
; {u32 hash, ptr owner, u64 offset, u64 type}, r14d = member hash. Logs the weapon-wheel media members so the
; payload learns the live object the UI reads them from.
SITE equ 0x25ca33c           ; mov byte [rbp-0x2a5], 1 (7 bytes)
WCNT equ CTL+0x510           ; u32 walker hits (moved out of the event ring, which spans 0x840..0xc40)
WIDX equ CTL+0x518           ; u32 next entry
WHINT equ CTL+0x51c          ; u32 1: the host knows the hint-widget class: its two texts aren't logged (they flooded
                             ; the ring as the phone opened and pushed the app list's hit out: our apps came seconds late)
WENT equ CTL+0xc40           ; 16 x 32 bytes {obj, slot, hash, offset}
%include "spring.inc"       ; entered from SB_WK (its tail runs the site's mov byte [rbp-0x2a5], 1): done -> the tail
ORG WK_BODY
    lock inc dword [WCNT]
    cmp dword [WHINT], 0
    jne .list
    cmp r14d, 0xb0eb3848         ; _widgetSubheaderRawText (string format probe)
    je .log
    cmp r14d, 0x2e28dfdc         ; _widgetHeaderRawText
    je .log
    ; (not _widgetHeaderText / _widgetSubheaderText: app screens bind those dozens of times, which flooded the
    ; 16-entry ring on the phone's first open and pushed the hint-widget hit out before the host read it)
.list:
    cmp r14d, 0x5bb4c195         ; UiHomeScreenApp._homeScreenDynamicAppList (the app grid's list)
    je .log
    cmp r14d, 0x0992be21         ; UiHomeScreenApp._focusedIndex (the grid's setFocus: G cave's notice after ours)
    je .log
    jmp SB_WK+SB_TAIL
.log:
    push rax
    push rcx
    mov ecx, 1
    lock xadd dword [WIDX], ecx
    and ecx, 15
    shl ecx, 5
    lea rax, [WENT]
    add rax, rcx
    mov [rax], r12
    mov [rax+8], rdx
    mov [rax+16], r14
    mov rcx, [rdx+0x10]
    mov [rax+24], rcx
    pop rcx
    pop rax
    jmp SB_WK+SB_TAIL
