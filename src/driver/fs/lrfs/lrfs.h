#ifndef _LAZY_RAMFS_H
#define _LAZY_RAMFS_H

#include "../../../common.h"
#include "../vfs/vfs.h"

typedef struct
{
    u32int num_files;
} lrfs_rd_header_t;

typedef struct
{
    u8int magic;
    s8int name[64];  // Relative path from the initrd root.
    u32int offset;   // Offset in initrd for start.
    u32int length;
} lrfs_file_header_t;

vfs_node_t* lrfs_init( u32int address );

#endif
