#ifndef _VFS_H
#define _VFS_H

#include "i386/common.h"
#include <stdbool.h>

#define FS_FILE        0x01
#define FS_DIRECTORY   0x02
#define FS_CHARDEVICE  0x03
#define FS_BLOCKDEVICE 0x04
#define FS_PIPE        0x05
#define FS_SYMLINK     0x06
#define FS_MOUNTPOINT  0x08 // skip 0x07 for shifting!

struct _vfs_node; // for typedefs
typedef void (*open_type_t)( struct _vfs_node* );
typedef void (*close_type_t)( struct _vfs_node* );
typedef u32int (*read_type_t)( struct _vfs_node*, u32int, u32int, u8int* );
typedef u32int (*write_type_t)( struct _vfs_node*, u32int, u32int, u8int* );
typedef struct dirent* (*readdir_type_t)( struct _vfs_node*, u32int );
typedef struct _vfs_node* (*finddir_type_t)( struct _vfs_node*, char* name );

typedef struct _vfs_node
{
    char name[128];     // The filename.
    u32int mask;        // permission
    u32int uid;         // owner usr
    u32int gid;         // owner group
    u32int flags;
    u32int inode;       
    u32int length;
    u32int impl;
    
    open_type_t open;
    close_type_t close;
    read_type_t read;
    write_type_t write;
    readdir_type_t readdir;
    finddir_type_t finddir;

    struct _vfs_node* ptr; // Used by mountpoints and symlinks.
    struct _vfs_node* parent;
} vfs_node_t;

typedef struct dirent
{
    char name[128]; // Filename.
    u32int ino;     // Inode number. Required by POSIX.
} dirent_t;

extern vfs_node_t* vfs_root;

void open_fs( vfs_node_t* node, u8int read, u8int write ) ;
void close_fs( vfs_node_t* node );
u32int read_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer );
u32int write_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer );
dirent_t* readdir_fs( vfs_node_t* node, u32int index );
vfs_node_t* finddir_fs( vfs_node_t* node, char* name );
vfs_node_t* vfs_lookup( const char* path );
bool vfs_set_root( vfs_node_t* filesystem );
bool vfs_mount( const char* path, vfs_node_t* filesystem );
bool vfs_unmount( const char* path );

#endif
