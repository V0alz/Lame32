#include "panic.h"
#include "common.h"
#include "elf.h"
#include "driver/vga/vga.h"
#include "libk/kprintf.h"

static void print_stack_trace();

extern elf_t kernel_elf;

void panic( const char* msg )
{
    kprintf( "\n[PANIC] %s\n", msg );
    kprintf( "[INFO] Call stack:\n" );
    print_stack_trace();

    kprintf( "[PANIC] System halted." );
    for( ;; );
}

void print_stack_trace()
{
    u32int *ebp, *eip;
    asm( "mov %%ebp, %0" : "=r" (ebp) );
    
    while( ebp )
    {
        eip = ebp + 1;
        kprintf( "  0x%08X  %s\n", *eip, elf_lookup_symbol( *eip, &kernel_elf ) );
        ebp = (u32int*)*ebp;
    }
}
