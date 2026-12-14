// The speaker service ELF (service.c, built by the SDK Makefile), linked into audiod.elf.
    .section .rodata
    .balign 16
    .global spk_service_elf
spk_service_elf:
    .incbin SPK_ELF
    .balign 16
