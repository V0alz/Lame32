#include "cdfs.h"
#include "../../../common.h"
#include "../../../libk/kheap.h"
#include "../../../libk/kprintf.h"
#include <stdbool.h>

#define CD_SECTOR_SIZE 2048
#define ATA_STATUS_BSY 0x80
#define ATA_STATUS_DRQ 0x08
#define ATA_STATUS_ERR 0x01
#define ATA_CMD_IDENTIFY_PACKET 0xA1
#define ATA_CMD_PACKET 0xA0
#define SCSI_READ_10 0x28

typedef struct
{
    u16int io;
    u16int control;
    u8int drive;
} atapi_device_t;

typedef struct
{
    u32int extent;
    u32int length;
    u8int flags;
    char name[128];
} cdfs_entry_t;

static const u16int channel_io[] = { 0x1F0, 0x170 };
static const u16int channel_control[] = { 0x3F6, 0x376 };
static atapi_device_t cd_device;
static bool cd_device_found;
static u8int sector_buffer[CD_SECTOR_SIZE];
static dirent_t current_dirent;

static bool atapi_wait( u16int io, bool need_drq )
{
    for( u32int i = 0; i < 1000000; i++ )
    {
        u8int status = inportb( io + 7 );
        if( status == 0 || status == 0xFF )
            return false;
        if( status & ATA_STATUS_BSY )
            continue;
        if( status & ATA_STATUS_ERR )
            return false;
        if( !need_drq || (status & ATA_STATUS_DRQ) )
            return true;
    }

    return false;
}

static void atapi_delay( u16int control )
{
    inportb( control );
    inportb( control );
    inportb( control );
    inportb( control );
}

static bool atapi_probe( u16int io, u16int control, u8int drive )
{
    outportb( control, 0x02 );
    outportb( io + 6, 0xA0 | (drive << 4) );
    atapi_delay( control );
    outportb( io + 1, 0 );
    outportb( io + 4, 0 );
    outportb( io + 5, 0 );
    outportb( io + 7, ATA_CMD_IDENTIFY_PACKET );

    if( !atapi_wait( io, true ) )
        return false;

    u16int configuration = inportw( io );
    for( u32int i = 1; i < 256; i++ )
        inportw( io );

    return (configuration & 0xC000) == 0x8000;
}

static bool atapi_read_sector( u32int lba, u8int* buffer )
{
    u16int io = cd_device.io;
    outportb( io + 6, 0xA0 | (cd_device.drive << 4) );
    atapi_delay( cd_device.control );

    if( !atapi_wait( io, false ) )
        return false;

    outportb( io + 1, 0 );
    outportb( io + 4, CD_SECTOR_SIZE & 0xFF );
    outportb( io + 5, CD_SECTOR_SIZE >> 8 );
    outportb( io + 7, ATA_CMD_PACKET );

    if( !atapi_wait( io, true ) )
        return false;

    u8int packet[12] = { 0 };
    packet[0] = SCSI_READ_10;
    packet[2] = (u8int)(lba >> 24);
    packet[3] = (u8int)(lba >> 16);
    packet[4] = (u8int)(lba >> 8);
    packet[5] = (u8int)lba;
    packet[8] = 1;

    for( u32int i = 0; i < sizeof(packet); i += 2 )
        outportw( io, (u16int)packet[i] | ((u16int)packet[i + 1] << 8) );

    u32int received = 0;
    while( received < CD_SECTOR_SIZE )
    {
        if( !atapi_wait( io, true ) )
            return false;

        u32int byte_count = inportb( io + 4 ) | ((u32int)inportb( io + 5 ) << 8);
        if( byte_count == 0 )
            return false;

        for( u32int i = 0; i < byte_count; i += 2 )
        {
            u16int word = inportw( io );
            if( received < CD_SECTOR_SIZE )
                buffer[received] = (u8int)word;

            received++;

            if( i + 1 < byte_count )
            {
                if( received < CD_SECTOR_SIZE )
                    buffer[received] = (u8int)(word >> 8);

                received++;
            }
        }
    }

    return atapi_wait( io, false );
}

static u16int read_le16( const u8int* data )
{
    return (u16int)data[0] | ((u16int)data[1] << 8);
}

static u32int read_le32( const u8int* data )
{
    return (u32int)data[0] | ((u32int)data[1] << 8) | ((u32int)data[2] << 16) | ((u32int)data[3] << 24);
}

static bool iso_read_entry( vfs_node_t* directory, u32int wanted, cdfs_entry_t* entry )
{
    u32int visible_index = 0;

    for( u32int offset = 0; offset < directory->length; offset += CD_SECTOR_SIZE )
    {
        u32int lba = directory->inode + offset / CD_SECTOR_SIZE;
        if( !atapi_read_sector( lba, sector_buffer ) )
        {
            kprintf( "CDFS: failed reading directory sector %u\n", lba );
            return false;
        }

        u32int bytes = directory->length - offset;
        if( bytes > CD_SECTOR_SIZE )
            bytes = CD_SECTOR_SIZE;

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

static u32int cdfs_read( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( (node->flags & 0x07) != FS_FILE || offset >= node->length )
        return 0;

    if( size > node->length - offset )
        size = node->length - offset;

    u32int copied = 0;
    while( copied < size )
    {
        u32int file_offset = offset + copied;
        u32int lba = node->inode + file_offset / CD_SECTOR_SIZE;
        u32int sector_offset = file_offset % CD_SECTOR_SIZE;
        if( !atapi_read_sector( lba, sector_buffer ) )
        {
            kprintf( "CDFS: iso9660 driver failed reading file sector %u\n", lba );
            return copied;
        }

        u32int chunk = CD_SECTOR_SIZE - sector_offset;
        if( chunk > size - copied )
            chunk = size - copied;

        memcpy( buffer + copied, sector_buffer + sector_offset, chunk );
        copied += chunk;
    }

    return copied;
}

static dirent_t* cdfs_readdir( vfs_node_t* node, u32int index )
{
    cdfs_entry_t entry;
    if( !iso_read_entry( node, index, &entry ) )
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

static vfs_node_t* cdfs_finddir( vfs_node_t* node, char* name )
{
    for( u32int index = 0; ; index++ )
    {
        cdfs_entry_t entry;
        if( !iso_read_entry( node, index, &entry ) )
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
            result->flags = (entry.flags & 0x02) ? FS_DIRECTORY : FS_FILE;
            result->read = cdfs_read;

            if( result->flags == FS_DIRECTORY )
            {
                result->readdir = cdfs_readdir;
                result->finddir = cdfs_finddir;
            }

            return result;
        }
    }
}

vfs_node_t* cdfs_init( void )
{
    cd_device_found = false;
    for( u32int channel = 0; channel < 2 && !cd_device_found; channel++ )
    {
        for( u8int drive = 0; drive < 2; drive++ )
        {
            if( atapi_probe( channel_io[channel], channel_control[channel], drive ) )
            {
                cd_device.io = channel_io[channel];
                cd_device.control = channel_control[channel];
                cd_device.drive = drive;
                cd_device_found = true;
                break;
            }
        }
    }

    if( !cd_device_found )
        return 0;

    bool volume_found = false;
    for( u32int lba = 16; lba < 80; lba++ )
    {
        if( !atapi_read_sector( lba, sector_buffer ) )
        {
            kprintf( "CDFS: failed reading volume descriptor at %u\n", lba );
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
        kprintf( "CDFS: no ISO 9660 primary volume descriptor found\n" );
        return 0;
    }

    if( read_le16( &sector_buffer[128] ) != CD_SECTOR_SIZE || sector_buffer[156] < 34 || !(sector_buffer[156 + 25] & 0x02) )
    {
        kprintf( "CDFS: unsupported ISO 9660 volume\n" );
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
    root->flags = FS_DIRECTORY;
    root->read = cdfs_read;
    root->readdir = cdfs_readdir;
    root->finddir = cdfs_finddir;

    kprintf( "CDFS: ISO 9660 ATAPI drive found\n" );
    return root;
}
