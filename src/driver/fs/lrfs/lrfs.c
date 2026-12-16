#include "lrfs.h"
#include "../vfs/vfs.h"
#include "../../../libk/kheap.h"
#include "../../../libk/kprintf.h"

dirent_t dirent;
lrfs_rd_header_t* initrd_header;
lrfs_file_header_t* initrd_file_headers;
vfs_node_t* rd_root = 0;
vfs_node_t* rd_nodes = 0;
u32int nroot_nodes; 

static u32int lrfs_read( vfs_node_t* node, u32int offset, u32int size, u8int* buf )
{
    lrfs_file_header_t head = initrd_file_headers[node->inode];
    if( head.length < offset )
        return 0;

    if( head.length < offset + size )
        size = head.length - offset;

    memcpy( buf, (u8int*)(head.offset + offset), size );
    return size;
}

static dirent_t* lrfs_readdir( vfs_node_t* node, u32int index )
{
    if( index >= nroot_nodes )
        return 0;

    strcpy( dirent.name, rd_nodes[index].name );
    dirent.name[strlen( rd_nodes[index].name )] = 0;
    dirent.ino = rd_nodes[index].inode;
    return &dirent;
}

static vfs_node_t* lrfs_finddir( vfs_node_t* node, char* dir )
{
    for( int i = 0; i < nroot_nodes; i++ )
        if( !strcmp( rd_nodes[i].name, dir ) )
            return &rd_nodes[i];

    return 0;
}

vfs_node_t* lrfs_init( u32int address )
{
    initrd_header = (lrfs_rd_header_t*)address;
    initrd_file_headers = (lrfs_file_header_t*)(address + sizeof(lrfs_rd_header_t));

    rd_root = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
    memset( (u8int*)rd_root, 0, sizeof(vfs_node_t) );
    strcpy( rd_root->name, "lrfs/" );
    rd_root->flags = FS_DIRECTORY;
    rd_root->readdir = &lrfs_readdir;
    rd_root->finddir = &lrfs_finddir;
    
    nroot_nodes = initrd_header->num_files;    
    rd_nodes = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) * initrd_header->num_files );
    memset( (u8int*)rd_nodes, 0, sizeof(vfs_node_t) * initrd_header->num_files );
    for( int i = 0; i < initrd_header->num_files; i++ )
    {
        initrd_file_headers[i].offset += address;
        strcpy( rd_nodes[i].name, initrd_file_headers[i].name );
        rd_nodes[i].length = initrd_file_headers[i].length;
        rd_nodes[i].inode = i;
        rd_nodes[i].flags = FS_FILE;
        rd_nodes[i].read = &lrfs_read;
    }
    
    return rd_root;
}
