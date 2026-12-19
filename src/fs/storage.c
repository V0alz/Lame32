#include "fs/storage.h"
#include "fs/vfs/vfs.h"
#include "fs/lrfs/lrfs.h"
#include "fs/iso9660/iso9660.h"
#include "fs/udf/udf.h"
#include "fs/fat12/fat12.h"
#include "drivers/cdrom/ahci.h"
#include "drivers/cdrom/atapi.h"
#include "libk/kprintf.h"

typedef struct
{
    char* name;
    const char* path;
    const char* format;
    vfs_node_t* root;
    bool mounted;
} storage_mount_t;

static vfs_node_t bootstrap_root;

// #ifdef _TEST_OPTICAL_READ
// static void optical_read_smoke_test( void )
// {
//     vfs_node_t* mounts = finddir_fs( vfs_root, "mnt" );
//     vfs_node_t* cd = finddir_fs( mounts, "cd0" );
//     vfs_node_t* boot = finddir_fs( cd, "boot" );
//     vfs_node_t* grub = finddir_fs( boot, "grub" );
//     vfs_node_t* config = finddir_fs( grub, "grub.cfg" );
//     u8int buffer[129];
//     u32int count = config ? read_fs( config, 0, sizeof(buffer) - 1, buffer ) : 0;
//     if( !count )
//     {
//         kprintf( "[ERROR] Storage: Could not read /mnt/cd0/boot/grub/grub.cfg.\n" );
//         return;
//     }

//     buffer[count] = '\0';
//     kprintf( "[INFO] Storage: Read %u bytes from /mnt/cd0/boot/grub/grub.cfg:\n%s\n", count, buffer );
// }
// #endif

void storage_init( u32int initrd_address )
{
    vfs_node_t* initrd_root = initrd_address ? lrfs_init( initrd_address ) : 0;
    if( initrd_address && !initrd_root )
        kprintf( "[ERROR] Storage: Could not initialize the initrd filesystem.\n" );

    bool root_initialized = initrd_root && vfs_set_root( initrd_root );
    if( initrd_root && !root_initialized )
        kprintf( "[ERROR] VFS: Could not set the initrd as the root filesystem.\n" );

    if( !root_initialized )
    {
        memset( (u8int*)&bootstrap_root, 0, sizeof(bootstrap_root) );
        bootstrap_root.name[0] = '/';
        bootstrap_root.flags = FS_DIRECTORY;
        if( !vfs_set_root( &bootstrap_root ) )
        {
            kprintf( "[ERROR] VFS: Could not initialize the root filesystem namespace.\n" );
            return;
        }
    }

    block_device_t* optical_device = ahci_optical_init();
    if( !optical_device )
        optical_device = atapi_init();

    storage_mount_t mounts[] = {
        { "cd0", "/mnt/cd0", "ISO 9660", iso9660_init( optical_device ), false },
        { "dvd0", "/mnt/dvd0", "UDF", udf_init( optical_device ), false },
        { "fd0", "/mnt/fd0", "FAT12", fat12_init(), false }
    };
    const u32int count = sizeof(mounts) / sizeof(mounts[0]);
    bool filesystem_mounted = false;
    for( u32int i = 0; i < count; i++ )
    {
        if( !mounts[i].root )
            continue;

        if( !vfs_mount( mounts[i].path, mounts[i].root ) )
        {
            kprintf( "[ERROR] VFS: Could not mount %s at %s.\n", mounts[i].format, mounts[i].path );
            continue;
        }

        mounts[i].mounted = true;
        filesystem_mounted = true;
        kprintf( "[INFO] Storage: Mounted %s at %s\n", mounts[i].format, mounts[i].path );
    }

    storage_mount_t* selected = 0;
    u32int matches = 0;
    vfs_node_t* mount_directory = finddir_fs( vfs_root, "mnt" );
    for( u32int i = 0; i < count; i++ )
    {
        if( !mounts[i].mounted )
            continue;

        vfs_node_t* mount = finddir_fs( mount_directory, mounts[i].name );
        vfs_node_t* marker = finddir_fs( mount, "boot.inf" );
        if( marker && (marker->flags & 0x07) == FS_FILE )
        {
            selected = &mounts[i];
            matches++;
            kprintf( "[INFO] Storage: Found /boot.inf on %s.\n", mounts[i].path );
        }
    }

    if( matches == 0 )
        kprintf( "[ERROR] Storage: No mounted filesystem contains /boot.inf; keeping the current root.\n" );
    else if( matches > 1 )
        kprintf( "[ERROR] Storage: Multiple filesystems contain /boot.inf; keeping the current root.\n" );
    else if( !vfs_set_root( selected->root ) )
    {
        kprintf( "[ERROR] VFS: Could not set %s as the root filesystem.\n", selected->path );
        selected = 0;
    }
    else
    {
        kprintf( "[INFO] VFS: Using %s as the root filesystem.\n", selected->path );
        if( initrd_root && !vfs_mount( "/mnt/initrd", initrd_root ) )
            kprintf( "[ERROR] VFS: Could not remount the initrd at /mnt/initrd.\n" );
        
        for( u32int i = 0; i < count; i++ )
            if( mounts[i].mounted && &mounts[i] != selected && !vfs_mount( mounts[i].path, mounts[i].root ) )
                kprintf( "[ERROR] VFS: Could not remount %s at %s.\n", mounts[i].format, mounts[i].path );
    }

    if( matches != 1 )
        selected = 0;

    if( !filesystem_mounted && !initrd_root )
        kprintf( "[WARN] Storage: No usable filesystem was found.\n" );
}
