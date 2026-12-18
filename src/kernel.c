#include "common.h"
#include "driver/vga/vga.h"
#include "multiboot.h"
#include "cpu/gdt.h"
#include "pit.h"
#include "mmu/vmm.h"
#include "mmu/pmm.h"
#include "elf.h"
#include "panic.h"

#include "libk/cpuid.h"
#include "driver/kb/kb.h"
#include "driver/cdrom/atapi.h"
#include "libk/kheap.h"
#include "libk/kprintf.h"
#include "fs/vfs/vfs.h"
#include "fs/lrfs/lrfs.h"
#include "fs/iso9660/iso9660.h"
#include "fs/udf/udf.h"
#include "fs/fat12/fat12.h"
#include "threading/thread.h"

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

    vfs_node_t* initrd_root = initrd_loc ? lrfs_init( initrd_loc ) : 0;
    if( initrd_loc && !initrd_root )
        kprintf( "[ERROR] Storage: Could not initialize the initrd filesystem.\n" );

    if( !vfs_set_root( initrd_root ) )
        kprintf( "[ERROR] VFS: Could not set the initrd as the root filesystem.\n" );

    bool filesystem_mounted = false;
    block_device_t* optical_device = atapi_init();
    vfs_node_t* cd_root = iso9660_init( optical_device );
    if( cd_root )
    {
        if( vfs_mount( "/mnt/cd0", cd_root ) )
        {
            filesystem_mounted = true;
            kprintf( "[INFO] Storage: Mounted ISO 9660 at /mnt/cd0\n" );
        }
    }

    vfs_node_t* dvd_root = udf_init( optical_device );
    if( dvd_root )
    {
        if( vfs_mount( "/mnt/dvd0", dvd_root ) )
        {
            filesystem_mounted = true;
            kprintf( "[INFO] Storage: Mounted UDF at /mnt/dvd0\n" );
        }
        else
            kprintf( "[ERROR] VFS: Could not mount UDF at /mnt/dvd0\n" );
    }

    vfs_node_t* floppy_root = fat12_init();
    if( floppy_root )
        if( vfs_mount( "/mnt/fd0", floppy_root ) )
        {
            filesystem_mounted = true;
            kprintf( "[INFO] Storage: Mounted FAT12 at /mnt/fd0\n" );
        }

    if( !filesystem_mounted && !initrd_root )
        kprintf( "[WARN] Storage: No usable filesystem was found.\n" );

    kprintf( "\n[INFO] Boot: Initialization complete.\n" );
    kprintf( "[INFO] Available filesystems:\n" );
    struct dirent *node = 0;
    if( initrd_root )
        kprintf( "  /\n" );

    if( filesystem_mounted )
    {
        vfs_node_t* mounts = finddir_fs( vfs_root, "mnt" );
        if( mounts )
        {
            for( int mount_index = 0; (node = readdir_fs( mounts, mount_index )) != 0; mount_index++ )
            {
                char mount_name[128];
                u32int name_length = 0;
                while( name_length < sizeof(mount_name) - 1 && node->name[name_length] )
                {
                    mount_name[name_length] = node->name[name_length];
                    name_length++;
                }

                mount_name[name_length] = '\0';
                kprintf( "  /mnt/%s\n", mount_name );
            }
        }
    }

    if( thread_create( thread_smoke_test, 0 ) )
    {
        while( !thread_smoke_test_done )
            asm volatile( "pause" );
        kprintf( "[INFO] Threading: Kernel thread test passed.\n" );
    }

#ifdef _TEST_INT
    asm volatile( "int $0x3" );
    asm volatile( "int $0x4" );
#endif
    
    return 0;
}
