BITS 64
DEFAULT ABS
; Gallery operations through the stock script ABI. Args {0, 1, record, 'FBIC', serial, op}.
; 0 submit, 1 retire, 2 copy queue metadata and tracking handles under the same lock.
; Receipt is in our arena. A successor can finish an operation even after NCRET changes.
%ifidn __OUTPUT_FORMAT__,elf64
    global owntex_nc
    extern native_lock, manager, companion, buckets, heads, nodes, capacity
    extern take, drop, gallery, hash2, init, clear, assign, submit
%else
    native_lock equ 0xeab6f10
    manager     equ 0xc4710b0
    companion   equ 0xc71ecc0
    buckets     equ 0xeb92440
    heads       equ 0xeb92438
    nodes       equ 0xeb92428
    capacity    equ 0xeb92430
    take        equ 0x401050
    drop        equ 0x401000
    gallery     equ 0x6f8a550
    hash2       equ 0xcd8240
    init        equ 0x7b60d0
    clear       equ 0x7b1c20
    assign      equ 0x7b6320
    submit      equ 0x6af2560
%endif
%macro invoke 1
    mov eax, %1
    call rax
%endmacro

owntex_nc:
    cmp dword [rdi+0x10], 6
    jne .ignore
    mov rax, [rdi]
    cmp qword [rax+40], 2
    ja .ignore
    cmp qword [rax+24], 'FBIC'
    jne .ignore
    mov rcx, [rax+16]
    mov edx, [rax+32]
    cmp [rcx+60], edx
    jne .ignore
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp, 0x50
    mov rbx, rcx
    mov r12, rdi
    mov r14d, [rax+40]
    mov edi, native_lock          ; stock script handlers 0x7020730 and 0x7021270
    invoke take
    mov r15d, -2                  ; wrong generation / manager
    mov rax, [r12]
    mov ecx, [rax+0x7f4-0x650]   ; SESSION relative to NCARGS
    cmp ecx, [rbx+24]
    jne .out
    ; Published after the manager, cleared BEFORE destruction at 0x6b129df.
    mov rcx, [companion]
    test rcx, rcx
    jz .out
    cmp rcx, [rbx+16]
    jne .out
    mov r13, [manager]
    test r13, r13
    jz .out
    cmp r13, [rbx]
    jne .out
    lea rdi, [r13+0x7e70]
    invoke take
    cmp r13, [manager]
    jne .unlock
    mov rcx, [companion]
    cmp rcx, [rbx+16]
    jne .unlock
    cmp dword [r13+0x3b8c], 64
    jne .unlock
    mov rdx, [r13+0x3b90]
    test rdx, rdx
    jz .unlock
    cmp r14d, 2
    je .snapshot
    cmp rdx, [rbx+8]
    jne .unlock
    test r14d, r14d
    jnz .retire
    cmp dword [rbx+48], -1        ; at most one call for this input
    jne .already
    mov r15d, -3
    ; ABI check, GALLERY_APP_0 (first two slots). Keep its answer off
    ; NCRET: an app may still be reading its completed call there.
    mov rsi, r12
    mov rdi, rsp
    mov ecx, 6                    ; the full 0x30-byte NCCTX (nt.asm, pp.asm)
    rep movsq
    mov [rsp+8], rdi
    mov rdi, rsp
    invoke gallery
    lea rdi, [rsp+0x30]
    mov rax, 0xfc112024802f922d
    cmp [rdi], rax
    jne .unlock
    cmp dword [rdi+8], 0x942ec71a
    jne .unlock

    ; 0x6993601..36a2. The temporary engine string stays inline.
    xor eax, eax
    mov rdi, rsp
    mov ecx, 8
    rep stosq
    cmp byte [rbx+64+14], 0
    jne .unlock
    lea rdi, [rsp+8]
    xor esi, esi
    xor edx, edx
    invoke init
    lea rdi, [rsp+8]
    invoke clear
    mov edi, 2
    lea rsi, [rbx+64]
    invoke hash2
    mov [rsp], rax
    mov r15d, -4
    cmp rax, [rbx+32]
    jne .cleanup
    ; Global TxdStore, even on threads where the UI lookup uses a second map.
    mov r15d, -5
    mov ecx, [buckets]
    mov rdi, [heads]
    mov rsi, [nodes]
    test ecx, ecx
    jz .cleanup
    test rdi, rdi
    jz .cleanup
    test rsi, rsi
    jz .cleanup
    xor edx, edx
    div rcx
    mov eax, [rdi+rdx*4]
    mov rcx, [rsp]
    mov edx, 128
.chain:
    cmp eax, -1
    je .scan
    cmp eax, [capacity]
    jae .cleanup
    shl rax, 4
    cmp [rsi+rax], rcx
    je .cleanup
    mov eax, [rsi+rax+12]
    dec edx
    jnz .chain
    jmp .cleanup
.scan:
    mov r15d, -6
    mov rsi, [rbx+8]
    mov edx, 64
    xor edi, edi
.loop:
    cmp [rsi+8], rcx
    je .cleanup
    cmp dword [rsi], 10
    jne .next
    inc edi
.next:
    add rsi, 0x108
    dec edx
    jnz .loop
    mov r15d, -7
    test edi, edi
    jz .cleanup
    lea rax, [r13+0x7e18]         ; no free tracking node
    cmp [r13+0x7e10], rax
    je .cleanup
    lea rdi, [rsp+8]
    lea rsi, [rbx+64]
    invoke assign
    lea rax, [rbx+128]
    mov [rsp+0x18], rax
    mov dword [rsp+0x20], 65664
    mov dword [rsp+0x24], 1
    mov byte [rsp+0x28], 1
    mov rdi, r13
    lea rsi, [rbx+40]
    mov rdx, rsp
    invoke submit                 ; takes the recursive manager lock again
    mov r15d, eax
.cleanup:
    lea rdi, [rsp+8]
    invoke clear
    jmp .unlock
.already:
    mov r15d, [rbx+48]
    jmp .unlock

.snapshot:
    mov [rbx+8], rdx
    mov rsi, rdx
    lea rdi, [rbx+128]
    mov ecx, 64*0x108/8
    rep movsq
    lea rax, [r13+0x7dc8]
    mov rsi, [rax-8]
    xor ecx, ecx
.track:
    cmp rsi, rax
    je .count
    test rsi, rsi
    jz .unlock
    cmp ecx, 128
    jae .unlock
    mov edx, [rsi]
    mov [rdi+rcx*4], edx
    inc ecx
    mov rsi, [rsi+0x20]
    jmp .track
.count:
    mov [rbx+40], ecx
    jmp .flagged

.retire:                          ; 0x6993cc7..3d1f with ownership and idle checks
    mov r15d, -9
    cmp dword [rbx+48], 4
    jne .unlock
    cmp dword [rbx+52], 1
    je .flagged
    mov eax, [rbx+40]
    cmp eax, 64
    jae .unlock
    imul ecx, eax, 0x108
    add rdx, rcx
    cmp [rdx+0xfc], eax
    jne .unlock
    mov rax, [rbx+32]
    cmp [rdx+8], rax
    jne .unlock
    lea rax, [rbx+128]
    cmp [rdx+0x98], rax
    jne .unlock
    cmp dword [rdx+0xa0], 65664
    jne .unlock
    cmp byte [rdx+0x105], 1
    jne .unlock
    mov eax, [rdx]
    sub eax, 6
    cmp eax, 3
    ja .unlock
    cmp dword [rdx+0xf8], 0
    jne .unlock
    mov r15d, -10                 ; 8 may have published a handle since the host read it
    mov eax, [rbx+44]
    cmp [rdx+0x90], eax
    jne .unlock
    cmp byte [rdx+0x104], 0
    jne .flagged
    mov byte [rdx+0x104], 1
.flagged:
    mov r15d, 1
.unlock:
    lea rdi, [r13+0x7e70]
    invoke drop
.out:
    mov edi, native_lock
    invoke drop
    mov [rbx+48+r14*4], r15d     ; result, retirement or snapshot receipt last
    add rsp, 0x50
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
.ignore:
    ret
