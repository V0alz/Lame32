#include "vmm.h"
#include "pmm.h"
#include "../cpu/isr.h"
#include "../libk/kprintf.h"
#include "../panic.h"
#include <stdbool.h>

extern bool pmm_paging_enabled;

u32int* vmm_page_dir = (u32int*)PAGE_DIR_VIRTUAL_ADDR;
u32int* vmm_page_tables = (u32int*)PAGE_TABLE_VIRTUAL_ADDR;

page_directory_t* vmm_current_dir;

void page_fault( registers_t* r );

void vmm_init()
{
    u32int cr0;
    u8int attribs = PAGE_PRESENT | PAGE_WRITE;

    kprintf( "[INFO] Memory: Initializing virtual memory.\n" );
    isr_register_handler( PAGE_FAULT, page_fault );

    page_directory_t* page_dir = (page_directory_t*)pmm_alloc_page();
    memset( (u8int*)page_dir, 0, 0x1000 );

    page_dir[0] = pmm_alloc_page() | attribs;
    u32int* page_table = (u32int*)(page_dir[0] & PAGE_MASK);
    for( int i = 0; i < 1024; i++ )
        page_table[i] = i * 0x1000 | attribs;

    page_dir[1022] = pmm_alloc_page() | attribs;
    page_table = (u32int*)(page_dir[1022] & PAGE_MASK );
    memset( (u8int*)page_table, 0, 0x1000 );

    page_table[1023] = (u32int)page_dir | attribs;
    page_dir[1023] = (u32int)page_dir | attribs;

    vmm_switch_page_directory( page_dir );

    asm volatile( "mov %%cr0, %0" : "=r"(cr0) );
    cr0 |= 0x80000000;
    asm volatile( "mov %0, %%cr0" : : "r"(cr0) );

    u32int page_table_index = PAGE_DIR_IDX((PMM_STACK_ADDR >> 12));
    vmm_page_dir[page_table_index] = pmm_alloc_page() | attribs;
    memset( (u8int*)&vmm_page_tables[page_table_index * 1024], 0, 0x1000 );

    pmm_paging_enabled = true;
    kprintf( "[INFO] Memory: Paging enabled.\n" );
}

void vmm_switch_page_directory( page_directory_t* page_dir )
{
    vmm_current_dir = page_dir;
    asm volatile( "mov %0, %%cr3" : : "r" (page_dir) );
}

void vmm_map( u32int va, u32int pa, u32int flags )
{
    u32int vpage = va / 0x1000;
    u32int page_table_index = PAGE_DIR_IDX(vpage);

    if( vmm_page_dir[page_table_index] == 0 )
    {
        vmm_page_dir[page_table_index] = pmm_alloc_page() | PAGE_PRESENT | PAGE_WRITE;
        memset( (u8int*)&vmm_page_tables[page_table_index * 1024], 0, 0x1000 );
    }

    vmm_page_tables[vpage] = (pa & PAGE_MASK) | flags;
}

void vmm_unmap( u32int va )
{
    u32int vpage = va / 0x1000;
  
    vmm_page_tables[vpage] = 0;
    asm volatile( "invlpg (%0)" : : "a" (va) );
}

char vmm_get_mapping( u32int va, u32int* pa )
{
    u32int vpage = va / 0x1000;
    u32int page_table_index = PAGE_DIR_IDX(vpage);

    if( vmm_page_dir[page_table_index] == 0 )
        return 0;

    if( vmm_page_tables[vpage] != 0 )
    {
        if( pa )
            *pa = vmm_page_tables[vpage] & PAGE_MASK;
        
        return 1;
    }

    return 0;
}

void page_fault( registers_t* r )
{
    u32int cr2;
    asm( "mov %%cr2, %0" : "=r" (cr2) );

    kprintf( "[ERROR] Memory: Page fault at 0x%08X (address 0x%08X, error 0x%02X).\n", r->eip, cr2, r->err_code );
        
    panic( "" );
    for( ;; );
}
