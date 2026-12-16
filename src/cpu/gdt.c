#include "gdt.h"
#include "../common.h"
#include "isr.h"
#include "../libk/kprintf.h"

extern void gdt_flush( u32int ptr );
extern void idt_flush( u32int ptr );

gdt_entry_t gdt[5];
gdt_ptr_t gdtptr;
idt_gate_t idt[256];
idt_register_t idtptr;

void gdt_set_gate( int index, u64int base, u64int limit, u8int access_flag, u8int gran )
{
    gdt[index].low_base = (base & 0xFFFF);
    gdt[index].middle_base = (base >> 16 ) & 0xFF;
    gdt[index].high_base = (base >> 24) & 0xFF;

    gdt[index].low_limit = (limit & 0xFFFFFF);
    gdt[index].gran = ((limit >> 16) & 0x0F);

    gdt[index].gran |= (gran & 0xF0);
    gdt[index].flag_access = access_flag;
}

void gdt_init()
{
    gdtptr.limit = (sizeof(gdt_entry_t) * 5) - 1;
    gdtptr.base = (u32int)&gdt;

    gdt_set_gate( 0, 0, 0, 0, 0 );
    gdt_set_gate( 1, 0, 0xFFFFF, 0x9A, 0xCF );
    gdt_set_gate( 2, 0, 0xFFFFF, 0x92, 0xCF );
    gdt_set_gate( 3, 0, 0xFFFFF, 0xFA, 0xCF );
    //gdt_set_gate( 4, 0, 0xFFFFF, 0xF2, 0xCF );

    gdt_flush( (u32int)&gdtptr );
    kprintf( "[INFO] CPU: GDT initialized.\n" );
}

void idt_set_gate( int index, u32int handler )
{
    idt[index].zero = 0;
    idt[index].low_offset = handler & 0xFFFF;
    idt[index].high_offset = (handler >> 16) & 0xFFFF;

    idt[index].selector = KERNEL_CS;
    idt[index].flags = 0x8E;//| 0x60; // when ready for usermode use this OR
}

void idt_init()
{
    idtptr.limit = sizeof(idt_gate_t) * 256 - 1;
    idtptr.base = (u32int)&idt;
    memset( (u8int*)&idt, 0, sizeof(idt_gate_t) * 256 );

    isr_setup();

    idt_flush( (u32int)&idtptr );
    kprintf( "[INFO] Interrupts: IDT initialized.\n" );
}
