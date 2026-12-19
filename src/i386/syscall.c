#include "i386/syscall.h"

#include "fs/vfs/vfs.h"
#include "i386/common.h"
#include "i386/kernel/isr.h"
#include "i386/mmu/vmm.h"
#include "i386/threading/thread.h"
#include "kernel/process.h"
#include "i386/vga.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#define MAX_OPEN_FILES 32
#define MAX_IO_SIZE 4096
#define MAX_PATH_SIZE 128
#define PROCESS_ID 1

typedef struct
{
    vfs_node_t* node;
    u32int offset;
    bool readable;
    bool writable;
} open_file_t;

static open_file_t file_descriptors[MAX_OPEN_FILES];

static s32int user_copy_string( u32int address, char* destination, u32int capacity )
{
    for( u32int i = 0; i < capacity; i++ )
    {
        if( address > 0xFFFFFFFF - i || !vmm_user_range_valid( address + i, 1 ) )
            return -EFAULT;

        destination[i] = ((const char*)(uintptr_t)address)[i];
        if( destination[i] == '\0' )
            return 0;
    }

    return -ENAMETOOLONG;
}

static s32int user_stat_node( vfs_node_t* node, u32int address )
{
    if( !node || !vmm_user_range_valid( address, sizeof(struct stat) ) )
        return -EFAULT;

    struct stat status;
    memset( (u8int*)&status, 0, sizeof(status) );
    status.st_ino = node->inode;
    status.st_mode = (node->flags & 0x07) == FS_DIRECTORY ? S_IFDIR : S_IFREG;
    status.st_mode |= node->mask & 0777;
    status.st_nlink = 1;
    status.st_size = node->length;
    *(struct stat*)(uintptr_t)address = status;
    return 0;
}

static s32int user_stat_console( u32int address )
{
    if( !vmm_user_range_valid( address, sizeof(struct stat) ) )
        return -EFAULT;

    struct stat status;
    memset( (u8int*)&status, 0, sizeof(status) );
    status.st_mode = S_IFCHR | 0666;
    status.st_nlink = 1;
    *(struct stat*)(uintptr_t)address = status;
    return 0;
}

static s32int syscall_open( u32int path_address, u32int flags )
{
    char path[MAX_PATH_SIZE];
    s32int result = user_copy_string( path_address, path, sizeof(path) );
    if( result < 0 )
        return result;

    vfs_node_t* node = vfs_lookup( path );
    if( !node )
        return -ENOENT;

    u32int access = flags & O_ACCMODE;
    if( access != O_RDONLY && access != O_WRONLY && access != O_RDWR )
        return -EINVAL;

    for( s32int fd = 3; fd < MAX_OPEN_FILES; fd++ )
    {
        if( file_descriptors[fd].node )
            continue;

        file_descriptors[fd].node = node;
        file_descriptors[fd].offset = 0;
        file_descriptors[fd].readable = access != O_WRONLY;
        file_descriptors[fd].writable = access != O_RDONLY;
        open_fs( node, file_descriptors[fd].readable, file_descriptors[fd].writable );
        return fd;
    }

    return -EMFILE;
}

static s32int syscall_read( s32int fd, u32int buffer, u32int length )
{
    if( length > MAX_IO_SIZE )
        length = MAX_IO_SIZE;
    if( !vmm_user_range_valid( buffer, length ) )
        return -EFAULT;
    if( fd == 0 )
        return 0;
    if( fd < 3 || fd >= MAX_OPEN_FILES || !file_descriptors[fd].node )
        return -EBADF;

    open_file_t* file = &file_descriptors[fd];
    if( !file->readable )
        return -EBADF;

    u32int count = read_fs( file->node, file->offset, length, (u8int*)buffer );
    file->offset += count;
    return (s32int)count;
}

static s32int syscall_write( s32int fd, u32int buffer, u32int length )
{
    if( length > MAX_IO_SIZE )
        length = MAX_IO_SIZE;
    if( !vmm_user_range_valid( buffer, length ) )
        return -EFAULT;

    if( fd == 1 || fd == 2 )
    {
        for( u32int i = 0; i < length; i++ )
            vga_put( ((const char*)buffer)[i] );
        return (s32int)length;
    }

    if( fd < 3 || fd >= MAX_OPEN_FILES || !file_descriptors[fd].node )
        return -EBADF;

    open_file_t* file = &file_descriptors[fd];
    if( !file->writable )
        return -EBADF;

    u32int count = write_fs( file->node, file->offset, length, (u8int*)buffer );
    file->offset += count;
    return (s32int)count;
}

static s32int syscall_lseek( s32int fd, s32int offset, s32int origin )
{
    if( fd < 3 || fd >= MAX_OPEN_FILES || !file_descriptors[fd].node )
        return -EBADF;

    open_file_t* file = &file_descriptors[fd];
    int64_t base;
    if( origin == SEEK_SET )
        base = 0;
    else if( origin == SEEK_CUR )
        base = file->offset;
    else if( origin == SEEK_END )
        base = file->node->length;
    else
        return -EINVAL;

    int64_t next = base + offset;
    if( next < 0 || next > 0x7FFFFFFF )
        return -EINVAL;

    file->offset = (u32int)next;
    return (s32int)next;
}

void syscall_dispatch( registers_t* context )
{
    s32int result;
    switch( context->eax )
    {
        case SYS_EXIT:
            thread_exit();
            return;
        case SYS_READ:
            result = syscall_read( (s32int)context->ebx, context->ecx, context->edx );
            break;
        case SYS_WRITE:
            result = syscall_write( (s32int)context->ebx, context->ecx, context->edx );
            break;
        case SYS_OPEN:
            result = syscall_open( context->ebx, context->ecx );
            break;
        case SYS_CLOSE:
            if( context->ebx < 3 || context->ebx >= MAX_OPEN_FILES ||
                !file_descriptors[context->ebx].node )
                result = -EBADF;
            else
            {
                close_fs( file_descriptors[context->ebx].node );
                memset( (u8int*)&file_descriptors[context->ebx], 0, sizeof(open_file_t) );
                result = 0;
            }
            break;
        case SYS_LSEEK:
            result = syscall_lseek( (s32int)context->ebx, (s32int)context->ecx,
                                    (s32int)context->edx );
            break;
        case SYS_GETPID:
            result = PROCESS_ID;
            break;
        case SYS_BRK:
            result = process_set_break( context->ebx );
            if( result < 0 )
                result = -ENOMEM;
            break;
        case SYS_FSTAT:
            if( context->ebx < 3 )
                result = user_stat_console( context->ecx );
            else if( context->ebx >= MAX_OPEN_FILES || !file_descriptors[context->ebx].node )
                result = -EBADF;
            else
                result = user_stat_node( file_descriptors[context->ebx].node, context->ecx );
            break;
        case SYS_STAT:
        {
            char path[MAX_PATH_SIZE];
            result = user_copy_string( context->ebx, path, sizeof(path) );
            if( result == 0 )
            {
                vfs_node_t* node = vfs_lookup( path );
                result = node ? user_stat_node( node, context->ecx ) : -ENOENT;
            }
            break;
        }
        case SYS_ISATTY:
            if( context->ebx < 3 )
                result = 1;
            else if( context->ebx < MAX_OPEN_FILES && file_descriptors[context->ebx].node )
                result = 0;
            else
                result = -EBADF;
            break;
        case SYS_FORK:
        case SYS_WAIT:
        case SYS_LINK:
        case SYS_UNLINK:
        case SYS_EXECVE:
        case SYS_KILL:
            result = -ENOSYS;
            break;
        default:
            result = -ENOSYS;
            break;
    }

    context->eax = (u32int)result;
}
