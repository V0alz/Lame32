#include "panic.h"
#include "common.h"
#include "elf.h"
#include "libk/kprintf.h"

static void print_stack_trace();

extern elf_t kernel_elf;

void panic( const char* msg )
{
    kprintf( "*****\nSystem panic: %s\n** Stack Trace:\n", msg );
    print_stack_trace();
    kprintf( "*****\n" );
    for(;;);
}

void print_stack_trace()
{
    u32int *ebp, *eip;
    __asm__( "mov %%ebp, %0" : "=r" (ebp) );
    
    while( ebp )
    {
        eip = ebp + 1;
        kprintf( "**\t[0x%X] %s\n", *eip, elf_lookup_symbol( *eip, &kernel_elf ) );
        ebp = (u32int*)*ebp;
    }
}
