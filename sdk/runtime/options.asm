; Pad update 01.002.001. phoned fills the return displacement. Code space is execute-only (internals.md): no data in
; here, so the control block's address is an immediate (OPT_CTL in host.c; tests/hookwrite_test checks they agree).
bits 64
    and ecx, 0x100
    movzx eax, ax
    or eax, ecx
    or eax, edx
    pushfq
    cmp rbx, 0xe463630
    jne .store
    push rcx
    push rdx
    push r8
    mov r8d, eax
    mov rcx, strict qword 0x8073e6d0   ; CTL + 0x6d0 (ctl.inc CTL_VA): movabs
    ; Publish held (low 16), rising edge count and sample number in one store.
    mov rdx, [rcx+8]
    mov eax, 1
    shl rax, 32
    add rdx, rax
    test r8d, 0x800
    jz .sample
    test edx, 0x800
    jnz .sample
    add rdx, 0x10000
.sample:
    mov dx, r8w
    mov [rcx+8], rdx
    cmp qword [rcx], 0
    je .done
    mov eax, [rcx+16]
    test eax, eax
    jz .done
    cmp eax, [rcx+0x7f4-0x6d0]   ; SESSION
    jne .done
    rdtsc
    shl rdx, 32
    or rax, rdx
    sub rax, [rcx]
    cmp rax, 300000000
    ja .done
    and r8d, ~0x800
.done:
    mov eax, r8d
    pop r8
    pop rdx
    pop rcx
.store:
    popfq
    mov [rbx+0x30], eax
    db 0xe9
    dd 0
