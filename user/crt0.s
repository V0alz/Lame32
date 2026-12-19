.section .text
.global _start
.type _start, @function
_start:
    xor %ebp, %ebp
    call __libc_init_array
    push $0
    push $0
    push $0
    call main
    add $12, %esp
    push %eax
    call exit
1:
    jmp 1b
