#include "lrfs.h"
#include "../vfs/vfs.h"
#include "../../../libk/kheap.h"

dirent_t dirent;
lrfs_rd_header_t* initrd_header;
lrfs_file_header_t* initrd_file_headers;
vfs_node_t* rd_root;
vfs_node_t* rd_nodes;
u32int nroot_nodes; 

static u32int lrfs_read( vfs_node_t* node, u32int offset, u32int size, u8int* buf )
{
    lrfs_file_header_t head = initrd_file_headers[node->inode];
    if( offset > head.length )
        return 0;

    if( offset + size > head.length )
        size = head.length - offset;

    memcpy( buf, (u8int*)(head.offset + offset), size );
    return size;
}

static struct dirent* lrfs_readdir( vfs_node_t* node, u32int index )
{
    if( !index )
    {
        strcpy( dirent.name, "/" );
        dirent.name[1] = 0;
        dirent.ino = 0;
        return &dirent;
    }   

    index--;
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
    strcpy( rd_root->name, "initrd" );
    rd_root->mask = rd_root->uid = rd_root->gid = rd_root->length = rd_root->inode = 0;
    rd_root->flags = FS_DIRECTORY;
    rd_root->open = 0;
    rd_root->close = 0;
    rd_root->read = 0;
    rd_root->write = 0;
    rd_root->readdir = &lrfs_readdir;
    rd_root->finddir = &lrfs_finddir;
    rd_root->ptr = 0;
    rd_root->impl = 0;

    nroot_nodes = initrd_header->num_files;    
    rd_nodes = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) * initrd_header->num_files );
    for( int i = 0; i < initrd_header->num_files; i++ )
    {
        initrd_file_headers[i].offset += address;
        strcpy( &rd_nodes[i].name, &initrd_file_headers[i].name );
        rd_nodes[i].mask = rd_nodes[i].uid = rd_nodes[i].gid = 0;
        rd_nodes[i].length = initrd_file_headers[i].length;
        rd_nodes[i].inode = i;
        rd_nodes[i].flags = FS_FILE;
        rd_nodes[i].open = 0;
        rd_nodes[i].close = 0;
        rd_nodes[i].read = &lrfs_read;
        rd_nodes[i].write = 0;
        rd_nodes[i].readdir = 0;
        rd_nodes[i].finddir = 0;
        rd_nodes[i].impl = 0;
    }
    
    return rd_root;
}
