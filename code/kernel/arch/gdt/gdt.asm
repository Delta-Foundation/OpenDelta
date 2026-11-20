[bits 64]

global gdt_load

gdt_load:
    lgdt [rdi]

    mov eax, esi
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ret
