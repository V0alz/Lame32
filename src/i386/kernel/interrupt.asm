[BITS 32]

[extern isr_handler]
[extern irq_handler]

global syscall_stub

isr_common_stub:
    pusha
    push ds
    push es
    push fs
    push gs
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov eax, esp
    push eax
    mov eax, isr_handler
    call eax
    pop eax
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iret
    
irq_common_stub:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov eax, esp

    push eax
    mov eax, irq_handler
    call eax
    add esp, 4
    mov esp, eax

    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iret

syscall_stub:
    push byte 0
    push dword 128
    jmp isr_common_stub

%macro isr_handler_stub 1
global isr%1
isr%1:
        push byte 0 ; push 0 as error code
        push %1 ;  interrupt number
        jmp isr_common_stub 
%endmacro

%macro isr_error_handler_stub 1
global isr%1
isr%1:
        push %1 ; push the interrupt number
        jmp isr_common_stub ; jump to the common handler
%endmacro

%macro irq_handler_stub 2
global irq%1
irq%1:
        push byte 0
        push %2 ; push the interrupt number
        jmp irq_common_stub ; jump to the common handler
%endmacro


isr_handler_stub 0
isr_handler_stub 1
isr_handler_stub 2
isr_handler_stub 3
isr_handler_stub 4
isr_handler_stub 5
isr_handler_stub 6
isr_handler_stub 7
isr_error_handler_stub 8
isr_handler_stub 9
isr_error_handler_stub 10
isr_error_handler_stub 11
isr_error_handler_stub 12
isr_error_handler_stub 13
isr_error_handler_stub 14
isr_handler_stub 15
isr_handler_stub 16
isr_error_handler_stub 17
isr_handler_stub 18
isr_handler_stub 19
isr_handler_stub 20
isr_error_handler_stub 21
isr_handler_stub 22
isr_handler_stub 23
isr_handler_stub 24
isr_handler_stub 25
isr_handler_stub 26
isr_handler_stub 27
isr_handler_stub 28
isr_handler_stub 29
isr_handler_stub 30
isr_handler_stub 31
irq_handler_stub 0, 32
irq_handler_stub 1, 33
irq_handler_stub 2, 34
irq_handler_stub 3, 35
irq_handler_stub 4, 36
irq_handler_stub 5, 37
irq_handler_stub 6, 38
irq_handler_stub 7, 39
irq_handler_stub 8, 40
irq_handler_stub 9, 41
irq_handler_stub 10, 42
irq_handler_stub 11, 43
irq_handler_stub 12, 44
irq_handler_stub 13, 45
irq_handler_stub 14, 46
irq_handler_stub 15, 47
