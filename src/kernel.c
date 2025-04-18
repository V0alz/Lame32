#include "common.h"
#include "driver/vga/vga.h"
#include "multiboot.h"
#include "cpu/gdt.h"
#include "pit.h"
#include "mmu/vmm.h"
#include "mmu/pmm.h"
#include "elf.h"

#include "libk/cpuid.h"
#include "driver/kb/kb.h"
#include "libk/kheap.h"
#include "libk/kprintf.h"

elf_t kernel_elf;

void draw_bar( char restore_cursor )
{
    int tmp_x = vga_get_curx();
    int tmp_y = vga_get_cury();
    vga_set_cursor( 0, 0 );
    
    vga_set_col( 7, 0 );
    kprintf( "Lame32 - [Build: 0x%04X]", _KERN_VER );
    char buf[80 - vga_get_curx()];
    memset( (u8int*)buf, ' ', sizeof(buf) ); 
    kprintf( "%s", buf );
    vga_set_col( 0, 15 );

    if( restore_cursor )
        vga_set_cursor( tmp_x, tmp_y );
}

int kmain( struct multiboot* mb_ptr )
{
    vga_init();
    vga_clear();
    kprintf( "Booting Lame32!\n\r" );

    cpuid_detect();
    
    gdt_init();
    idt_init();
    pit_install();
    __asm__( "sti" );

    kernel_elf = elf_from_multiboot( mb_ptr );
    pmm_init( mb_ptr->mem_upper );
    vmm_init();

    u32int mmap_index = mb_ptr->mmap_addr;
    while( mmap_index < mb_ptr->mmap_addr + mb_ptr->mmap_length )
    {
        mmap_entry_t* map_entry = (mmap_entry_t*)mmap_index;
        if( map_entry->type == 1 )
            for( u32int i = map_entry->base_addr_low; i < map_entry->base_addr_low + map_entry->length_low; i += 0x1000 )
                pmm_free_page( i );

        mmap_index += map_entry->size + sizeof(u32int);
    }

    kb_install();

    kprintf( "\nLame32 boot sucessful!\n" );
    pit_wait( 2000 );

    vga_clear();
    draw_bar( 0 );

    kprintf( "%i\n", 666 );
    kprintf( "0x%08X\n", 666 );
    kprintf( "%s %s %s\n\0", cpuid_get_brand(), cpuid_get_family(), cpuid_get_model() );
    
#ifdef _TEST_INT
    asm volatile( "int $0x3" );
    asm volatile( "int $0x4" );
#endif
    
    return 0;
}
