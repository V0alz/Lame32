#include "iso9660.h"
#include "../../common.h"
#include "../../libk/kheap.h"
#include "../../libk/kprintf.h"
#include <stdbool.h>

#define ISO9660_SECTOR_SIZE 2048

struct dirent_t;

typedef struct
{
    u32int extent;
    u32int length;
    u8int flags;
    char name[128];
} iso9660_entry_t;

static dirent_t current_dirent;

static u16int read_le16( const u8int* data )
{
    return (u16int)data[0] | ((u16int)data[1] << 8);
}

static u32int read_le32( const u8int* data )
{
    return (u32int)data[0] | ((u32int)data[1] << 8) | ((u32int)data[2] << 16) | ((u32int)data[3] << 24);
}

static bool iso9660_read_entry( vfs_node_t* directory, u32int wanted, iso9660_entry_t* entry )
{
    u32int visible_index = 0;
    block_device_t* device = (block_device_t*)directory->impl;
    u8int sector_buffer[ISO9660_SECTOR_SIZE];

    for( u32int offset = 0; offset < directory->length; offset += ISO9660_SECTOR_SIZE )
    {
        u32int lba = directory->inode + offset / ISO9660_SECTOR_SIZE;
        if( !block_device_read_sector( device, lba, sector_buffer ) )
        {
            kprintf( "[ERROR] ISO9660: Could not read directory sector %u.\n", lba );
            return false;
        }

        u32int bytes = directory->length - offset;
        if( bytes > ISO9660_SECTOR_SIZE )
            bytes = ISO9660_SECTOR_SIZE;

        for( u32int pos = 0; pos < bytes; )
        {
            u8int record_length = sector_buffer[pos];
            if( record_length == 0 )
                break;
                
            if( record_length < 34 || pos + record_length > bytes )
                return false;

            u8int name_length = sector_buffer[pos + 32];
            if( name_length == 0 || 33 + name_length > record_length )
                return false;

            const u8int* raw_name = &sector_buffer[pos + 33];
            bool special = name_length == 1 && (raw_name[0] == 0 || raw_name[0] == 1);
            if( !special )
            {
                if( visible_index == wanted )
                {
                    u32int output_length = name_length;
                    if( output_length >= 2 && raw_name[output_length - 2] == ';' && raw_name[output_length - 1] >= '0' && raw_name[output_length - 1] <= '9' )
                        output_length -= 2;

                    if( output_length >= sizeof(entry->name) )
                        output_length = sizeof(entry->name) - 1;

                    for( u32int i = 0; i < output_length; i++ )
                    {
                        char c = (char)raw_name[i];
                        entry->name[i] = (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
                    }

                    entry->name[output_length] = '\0';
                    entry->extent = read_le32( &sector_buffer[pos + 2] ) + sector_buffer[pos + 1];
                    entry->length = read_le32( &sector_buffer[pos + 10] );
                    entry->flags = sector_buffer[pos + 25];

                    return true;
                }

                visible_index++;
            }

            pos += record_length;
        }
    }

    return false;
}

static u32int iso9660_read( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( (node->flags & 0x07) != FS_FILE || offset >= node->length )
        return 0;

    block_device_t* device = (block_device_t*)node->impl;
    u8int sector_buffer[ISO9660_SECTOR_SIZE];

    if( size > node->length - offset )
        size = node->length - offset;

    u32int copied = 0;
    while( copied < size )
    {
        u32int file_offset = offset + copied;
        u32int lba = node->inode + file_offset / ISO9660_SECTOR_SIZE;
        u32int sector_offset = file_offset % ISO9660_SECTOR_SIZE;
        if( !block_device_read_sector( device, lba, sector_buffer ) )
        {
            kprintf( "[ERROR] ISO9660: Could not read file sector %u.\n", lba );
            return copied;
        }

        u32int chunk = ISO9660_SECTOR_SIZE - sector_offset;
        if( chunk > size - copied )
            chunk = size - copied;

        memcpy( buffer + copied, sector_buffer + sector_offset, chunk );
        copied += chunk;
    }

    return copied;
}

static dirent_t* iso9660_readdir( vfs_node_t* node, u32int index )
{
    iso9660_entry_t entry;
    if( !iso9660_read_entry( node, index, &entry ) )
        return 0;

    u32int i = 0;
    while( i < sizeof(current_dirent.name) - 1 && entry.name[i] )
    {
        current_dirent.name[i] = entry.name[i];
        i++;
    }

    current_dirent.name[i] = '\0';
    current_dirent.ino = entry.extent;

    return &current_dirent;
}

static vfs_node_t* iso9660_finddir( vfs_node_t* node, char* name )
{
    for( u32int index = 0; ; index++ )
    {
        iso9660_entry_t entry;
        if( !iso9660_read_entry( node, index, &entry ) )
            return 0;

        if( strcmp( entry.name, name ) == 0 )
        {
            vfs_node_t* result = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
            if( !result )
                return 0;

            memset( (u8int*)result, 0, sizeof(vfs_node_t) );
            for( u32int i = 0; i < sizeof(result->name) - 1 && entry.name[i]; i++ )
                result->name[i] = entry.name[i];

            result->inode = entry.extent;
            result->length = entry.length;
            result->impl = node->impl;
            result->flags = (entry.flags & 0x02) ? FS_DIRECTORY : FS_FILE;
            result->read = iso9660_read;

            if( result->flags == FS_DIRECTORY )
            {
                result->readdir = iso9660_readdir;
                result->finddir = iso9660_finddir;
            }

            return result;
        }
    }
}

vfs_node_t* iso9660_init( block_device_t* device )
{
    if( !device || device->sector_size != ISO9660_SECTOR_SIZE )
    {
        kprintf( "[WARN] ISO9660: No supported block device was provided.\n" );
        return 0;
    }

    u8int sector_buffer[ISO9660_SECTOR_SIZE];

    bool volume_found = false;
    for( u32int lba = 16; lba < 80; lba++ )
    {
        if( !block_device_read_sector( device, lba, sector_buffer ) )
        {
            kprintf( "[INFO] ISO9660: No readable volume was found.\n" );
            return 0;
        }

        if( sector_buffer[0] == 255 )
            break;

        if( sector_buffer[0] == 1 && sector_buffer[1] == 'C' && sector_buffer[2] == 'D' && sector_buffer[3] == '0' && sector_buffer[4] == '0' && sector_buffer[5] == '1' && sector_buffer[6] == 1 )
        {
            volume_found = true;
            break;
        }
    }

    if( !volume_found )
    {
        kprintf( "[WARN] ISO9660: No primary volume descriptor was found.\n" );
        return 0;
    }

    if( read_le16( &sector_buffer[128] ) != ISO9660_SECTOR_SIZE || sector_buffer[156] < 34 || !(sector_buffer[156 + 25] & 0x02) )
    {
        kprintf( "[WARN] ISO9660: Unsupported volume.\n" );
        return 0;
    }

    vfs_node_t* root = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
    if( !root )
        return 0;

    memset( (u8int*)root, 0, sizeof(vfs_node_t) );
    root->name[0] = '/';
    root->name[1] = '\0';
    root->inode = read_le32( &sector_buffer[158] ) + sector_buffer[157];
    root->length = read_le32( &sector_buffer[166] );
    root->impl = (u32int)device;
    root->flags = FS_DIRECTORY;
    root->read = iso9660_read;
    root->readdir = iso9660_readdir;
    root->finddir = iso9660_finddir;

    return root;
}
