#ifndef GDT_H
#define GDT_H

#include "i386/common.h"

#define KERNEL_CS 0x08
#define KERNEL_DS 0x10
#define USER_CS 0x1B
#define USER_DS 0x23

typedef struct
{
    u16int low_limit;
    u16int low_base;
    u8int middle_base;
    u8int flag_access;
    u8int gran;
    u8int high_base;
} gdt_entry_t;

typedef struct
{
    u16int limit;
    u32int base;
} __attribute__((packed)) gdt_ptr_t;

typedef struct
{
    u16int low_offset;
    u16int selector;
    u8int zero;
    u8int flags;
    u16int high_offset;
} idt_gate_t;

typedef struct
{
    u16int limit;
    u32int base;
} __attribute__((packed)) idt_register_t;

typedef struct
{
    u32int previous;
    u32int esp0;
    u32int ss0;
    u32int esp1;
    u32int ss1;
    u32int esp2;
    u32int ss2;
    u32int cr3;
    u32int eip;
    u32int eflags;
    u32int eax;
    u32int ecx;
    u32int edx;
    u32int ebx;
    u32int esp;
    u32int ebp;
    u32int esi;
    u32int edi;
    u32int es;
    u32int cs;
    u32int ss;
    u32int ds;
    u32int fs;
    u32int gs;
    u32int ldt;
    u16int trap;
    u16int iomap_base;
} __attribute__((packed)) tss_entry_t;

void gdt_init();
void idt_init();
void idt_set_gate( int index, u32int handler );
void idt_set_user_gate( int index, u32int handler );
void gdt_set_kernel_stack( u32int stack );

#endif
