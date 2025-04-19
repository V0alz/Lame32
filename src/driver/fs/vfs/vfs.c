#include "vfs.h"

vfs_node_t* vfs_root = 0;

void open_fs( vfs_node_t* node, u8int read, u8int write )
{
    if( node->open )
        node->open( node );
}

void close_fs( vfs_node_t* node )
{
    if( node->close )
        node->close( node );
}

u32int read_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( node->read != 0 )
        return node->read( node, offset, size, buffer );
}

u32int write_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( node->write )
        return node->write( node, offset, size, buffer );
}

struct dirent* readdir_fs( vfs_node_t* node, u32int index )
{
    if( (node->flags & 0x07) == FS_DIRECTORY )
        return node->readdir ? node->readdir( node, index ) : 0;
}

vfs_node_t* finddir_fs( vfs_node_t* node, char* name )
{
    if( (node->flags & 0x07) == FS_DIRECTORY )
        return node->finddir ? node->finddir( node, name ) : 0;
}
