#include "pmm.h"
#include "vmm.h"
#include "../panic.h"
#include "../libk/kprintf.h"
#include <stdbool.h>

u32int pmm_stack_addr;
u32int pmm_stack_max;
u32int pmm_location;
bool pmm_paging_enabled = false;

void pmm_init( u32int start )
{
    kprintf( "MMU/PMM initalizing. 0x%08X\n", pmm_location );
    pmm_location = (start + 0x1000) & PAGE_MASK;
    
    kprintf( "\tPhysical start address: 0x%08X\n", pmm_location );
}

u32int pmm_alloc_page()
{
    if( !pmm_paging_enabled )
        return pmm_location += 0x1000;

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
        //kprintf( "0x%X  ", p );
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
