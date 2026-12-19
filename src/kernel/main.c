#include "i386/common.h"
#include "i386/vga.h"
#include "i386/multiboot.h"
#include "i386/kernel/gdt.h"
#include "i386/pit.h"
#include "i386/mmu/vmm.h"
#include "i386/mmu/pmm.h"
#include "i386/elf.h"

#include "libk/cpuid.h"
#include "drivers/kb/kb.h"
#include "libk/kheap.h"
#include "libk/kprintf.h"
#include "fs/storage.h"
#include "kernel/process.h"
#include "i386/threading/thread.h"

elf_t kernel_elf;
u32int initrd_loc = 0;
u32int initrd_end = 0;
extern u32int end;
static volatile u32int thread_smoke_test_done;

static void thread_smoke_test( void* argument )
{
    (void)argument;
    thread_smoke_test_done = 1;
}

static void draw_header( void )
{
    vga_set_cursor( 0, 0 );
    vga_set_col( 0, 7 );
    kprintf( "** Lame32 | Kernel build 0x%06X", _KERN_VER );

    u32int padding = 80 - vga_get_curx();
    for( u32int i = 0; i < padding; i++ )
        vga_put( ' ' );
        
    vga_set_col( 0, 15 );
    vga_set_cursor( 0, 2 );
}

int kmain( struct multiboot* mb_ptr )
{
    vga_init();
    vga_clear();
    kprintf( "[INFO] Boot: Starting Lame32.\n" );

    if( mb_ptr->mods_count > 0 )
    {
        initrd_loc = *((u32int*)mb_ptr->mods_addr);
        initrd_end = *(u32int*)(mb_ptr->mods_addr + 4);
    }

    cpuid_detect();
    
    gdt_init();
    idt_init();

    kernel_elf = elf_from_multiboot( mb_ptr );
    u32int pmm_start = (u32int)&end;
    if( initrd_end > pmm_start )
        pmm_start = initrd_end;
    
    pmm_init( pmm_start );
    vmm_init();
    heap_init();
    
    u32int mmap_index = mb_ptr->mmap_addr;
    while( mmap_index < mb_ptr->mmap_addr + mb_ptr->mmap_length )
    {
        mmap_entry_t* map_entry = (mmap_entry_t*)mmap_index;
        if( map_entry->type == 1 )
            for( u32int i = map_entry->base_addr_low; i < map_entry->base_addr_low + map_entry->length_low; i += 0x1000 )
                if( !initrd_loc || i >= initrd_end || i + 0x1000 <= initrd_loc )
                    pmm_free_page( i );

        mmap_index += map_entry->size + sizeof(u32int);
    }

    if( !threading_init() )
        kprintf( "[ERROR] Threading: Could not initialize the scheduler.\n" );

    if( initrd_loc )
        kprintf( "[INFO] Boot: Initrd loaded at 0x%08X-0x%08X.\n", initrd_loc, initrd_end );
    
    pit_install();
    kb_install();
    asm( "sti" );

    storage_init( initrd_loc );
    kprintf( "\n[INFO] Boot: Initialization complete.\n" );

    if( thread_create( thread_smoke_test, 0 ) )
    {
        while( !thread_smoke_test_done )
            asm volatile( "pause" );

        kprintf( "[INFO] Threading: Kernel thread test passed.\n" );
    }

    process_start_init( "/usr/bin/init.elf" );

    return 0;
}
