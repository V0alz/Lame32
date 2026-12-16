
MULTIBOOT_PAGE_ALIGN	equ 1<<0
MULTIBOOT_MEMORY_INFO	equ 1<<1
MULTIBOOT_HEADER_MAGIC	equ 0x1BADB002
MULTIBOOT_HEADER_FLAGS	equ MULTIBOOT_PAGE_ALIGN | MULTIBOOT_MEMORY_INFO 
MULTIBOOT_CHECKSUM	equ -(MULTIBOOT_HEADER_MAGIC + MULTIBOOT_HEADER_FLAGS)
[BITS 32]
[global start]

SECTION .text
ALIGN 4
global mboot
extern code
extern bss
extern end

SECTION .multiboot
mboot:
    ; This is the GRUB Multiboot header. A boot signature
    dd MULTIBOOT_HEADER_MAGIC
    dd MULTIBOOT_HEADER_FLAGS
    dd MULTIBOOT_CHECKSUM
    
    dd mboot
    dd code
    dd bss
    dd end
    dd start

[extern kmain]
start:
    cli
    mov esp, _sys_stack
    push ebx
    mov ebp, 0
    call kmain
idle:
    sti
    hlt
    jmp idle
.end:

SECTION .bss
    resb 32768
_sys_stack:
