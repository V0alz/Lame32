#include "i386/mmu/pmm.h"
#include "i386/mmu/vmm.h"
#include "i386/panic.h"
#include "libk/kprintf.h"
#include <stdbool.h>

u32int pmm_stack_addr;
u32int pmm_stack_max;
u32int pmm_location;
bool pmm_paging_enabled = false;

void pmm_init( u32int reserved_end )
{
    pmm_location = (reserved_end + 0xFFF) & PAGE_MASK;
    pmm_stack_addr = PMM_STACK_ADDR;
    pmm_stack_max = PMM_STACK_ADDR;

    kprintf( "[INFO] Memory: Physical allocator starts at 0x%08X.\n", pmm_location );
}

u32int pmm_alloc_page()
{
    if( !pmm_paging_enabled )
    {
        u32int page = pmm_location;
        pmm_location += 0x1000;
        return page;
    }

    if( pmm_stack_addr == PMM_STACK_ADDR )
        panic( "Out of memory" );

    pmm_stack_addr -= sizeof(u32int);
    u32int* stack = (u32int*)pmm_stack_addr;

    return *stack;
}

void pmm_free_page( u32int p )
{
    if( p < pmm_location )
        return;

    if( pmm_stack_max <= pmm_stack_addr )
    {
        vmm_map( pmm_stack_max, p, PAGE_PRESENT | PAGE_WRITE );
        pmm_stack_max += 4096;
    }
    else
    {
        u32int* stack = (u32int*)pmm_stack_addr;
        *stack = p;
        pmm_stack_addr += sizeof(u32int);
    }
}
