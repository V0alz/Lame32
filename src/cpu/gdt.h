#ifndef GDT_H
#define GDT_H

#include "../common.h"

#define KERNEL_CS 0x08;

struct gdt_entry
{
    u16int low_limit;
    u16int low_base;
    u8int middle_base;
    u8int flag_access;
    u8int gran;
    u8int high_base;
};
typedef struct gdt_entry gdt_entry_t;

struct gdt_ptr
{
    u16int limit;
    u32int base;
} __attribute__((packed));
typedef struct gdt_ptr gdt_ptr_t;

struct idt_gate
{
    u16int low_offset;
    u16int selector;
    u8int zero;
    u8int flags;
    u16int high_offset;
};
typedef struct idt_gate idt_gate_t;

struct idt_register
{
    u16int limit;
    u32int base;
} __attribute__((packed));
typedef struct idt_register idt_register_t;

void gdt_init();
void idt_init();
void idt_set_gate( int index, u32int handler );

#endif
