#include "i386/kernel/isr.h"
#include "i386/kernel/gdt.h"
#include "libk/kprintf.h"
#include "i386/common.h"
#include "i386/threading/thread.h"

void syscall_dispatch( registers_t* context );

char *exception_messages[] = {
    "Division By Zero",
    "Debug",
    "Non Maskable Interrupt",
    "Breakpoint",
    "Into Detected Overflow",
    "Out of Bounds",
    "Invalid Opcode",
    "No Coprocessor",

    "Double Fault",
    "Coprocessor Segment Overrun",
    "Bad TSS",
    "Segment Not Present",
    "Stack Fault",
    "General Protection Fault",
    "Page Fault",
    "Unknown Interrupt",

    "Coprocessor Fault",
    "Alignment Check",
    "Machine Check",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",

    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved"
};

isr_t isr_routines[32];
isr_t irq_routines[16];

void isr_register_handler( u8int index, isr_t handler )
{
    if( index > 31 )
        irq_routines[index - 32] = handler;
    else
        isr_routines[index] = handler;
}

void irq_remap()
{
    outportb( 0x20, 0x11 );
    outportb( 0xA0, 0x11 );
    outportb( 0x21, 0x20 );
    outportb( 0xA1, 0x28 );
    outportb( 0x21, 0x04 );
    outportb( 0xA1, 0x02 );
    outportb( 0x21, 0x01 );
    outportb( 0xA1, 0x01 );
    outportb( 0x21, 0x0 );
    outportb( 0xA1, 0x0 );
    kprintf( "[INFO] Interrupts: PIC remapped.\n" );
}

void isr_setup()
{
    memset( (u8int*)&isr_routines, 0, sizeof(isr_t) * 32 );
    memset( (u8int*)&irq_routines, 0, sizeof(isr_t) * 16 );

    idt_set_gate( 0, (u32int)isr0 );
    idt_set_gate( 1, (u32int)isr1 );
    idt_set_gate( 2, (u32int)isr2 );
    idt_set_gate( 3, (u32int)isr3 );
    idt_set_gate( 4, (u32int)isr4 );
    idt_set_gate( 5, (u32int)isr5 );
    idt_set_gate( 6, (u32int)isr6 );
    idt_set_gate( 7, (u32int)isr7 );
    idt_set_gate( 8, (u32int)isr8 );
    idt_set_gate( 9, (u32int)isr9 );
    idt_set_gate( 10, (u32int)isr10 );
    idt_set_gate( 11, (u32int)isr11 );
    idt_set_gate( 12, (u32int)isr12 );
    idt_set_gate( 13, (u32int)isr13 );
    idt_set_gate( 14, (u32int)isr14 );
    idt_set_gate( 15, (u32int)isr15 );
    idt_set_gate( 16, (u32int)isr16 );
    idt_set_gate( 17, (u32int)isr17 );
    idt_set_gate( 18, (u32int)isr18 );
    idt_set_gate( 19, (u32int)isr19 );
    idt_set_gate( 20, (u32int)isr20 );
    idt_set_gate( 21, (u32int)isr21 );
    idt_set_gate( 22, (u32int)isr22 );
    idt_set_gate( 23, (u32int)isr23 );
    idt_set_gate( 24, (u32int)isr24 );
    idt_set_gate( 25, (u32int)isr25 );
    idt_set_gate( 26, (u32int)isr26 );
    idt_set_gate( 27, (u32int)isr27 );
    idt_set_gate( 28, (u32int)isr28 );
    idt_set_gate( 29, (u32int)isr29 );
    idt_set_gate( 30, (u32int)isr30 );
    idt_set_gate( 31, (u32int)isr31 );

    irq_remap();
    idt_set_gate( 32, (u32int)irq0 );
    idt_set_gate( 33, (u32int)irq1 );
    idt_set_gate( 34, (u32int)irq2 );
    idt_set_gate( 35, (u32int)irq3 );
    idt_set_gate( 36, (u32int)irq4 );
    idt_set_gate( 37, (u32int)irq5 );
    idt_set_gate( 38, (u32int)irq6 );
    idt_set_gate( 39, (u32int)irq7 );
    idt_set_gate( 40, (u32int)irq8 );
    idt_set_gate( 41, (u32int)irq9 );
    idt_set_gate( 42, (u32int)irq10 );
    idt_set_gate( 43, (u32int)irq11 );
    idt_set_gate( 44, (u32int)irq12 );
    idt_set_gate( 45, (u32int)irq13 );
    idt_set_gate( 46, (u32int)irq14 );
    idt_set_gate( 47, (u32int)irq15 );
    idt_set_user_gate( SYSCALL_VECTOR, (u32int)syscall_stub );
}

void isr_handler( registers_t* r )
{
    if( r->int_no == SYSCALL_VECTOR )
    {
        syscall_dispatch( r );
        return;
    }

    isr_t handler = (r->int_no < 32) ? isr_routines[r->int_no] : 0;
    if( handler )
        handler( r );
    else
        kprintf( "[ERROR] CPU exception %u: %s.\n", r->int_no, exception_messages[r->int_no] );
}

registers_t* irq_handler( registers_t* r )
{
    isr_t handler = irq_routines[r->int_no - 32];
    if( handler )
        handler( r );

    if( r->int_no >= 40 )
        outportb( 0xA0, 0x20 );

    outportb( 0x20, 0x20 );

    return r->int_no == IRQ0 ? thread_schedule( r ) : r;
}
