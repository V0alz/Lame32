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
#include  "driver/fs/vfs/vfs.h"
#include "driver/fs/lrfs/lrfs.h"
#include "driver/fs/cdfs/cdfs.h"

elf_t kernel_elf;
u32int initrd_loc = 0;
u32int initrd_end = 0;
extern u32int end;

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

    kprintf( "initrd loc: %x / %x\n", initrd_loc, initrd_end );
    vfs_root = cdfs_init();
    if( !vfs_root && initrd_loc )
        vfs_root = lrfs_init( initrd_loc );

    pit_install();
    __asm__( "sti" );
    kb_install();

    kprintf( "\nLame32 boot sucessful!\n" );
    pit_wait( 2500 );

    vga_clear();
    draw_bar( 0 );

    kprintf( "Reading filesystem\n" );
    int i = 0;
    struct dirent *node = 0;
    if( vfs_root )
    {
        while( (node = readdir_fs( vfs_root, i++ )) != 0 )
            kprintf( "Found file %s\n", node->name );
    }
    else
    {
        kprintf( "No filesystem found\n" );
    }

#ifdef _TEST_INT
    asm volatile( "int $0x3" );
    asm volatile( "int $0x4" );
#endif
    
    return 0;
}
