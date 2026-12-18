#include "fat12.h"
#include "../../common.h"
#include "../../driver/floppy/fdc.h"
#include "../../libk/kheap.h"
#include "../../libk/kprintf.h"
#include <stdbool.h>

#define FAT12_SECTOR_SIZE 512
#define FAT12_DISK_SECTORS 2880
#define FAT12_ROOT_ENTRY_SIZE 32

typedef struct
{
    char name[13];
    u16int cluster;
    u32int size;
    u8int attributes;
} fat12_entry_t;

static u8int sector_buffer[FAT12_SECTOR_SIZE];
static u32int total_sectors;
static u32int sectors_per_fat;
static u32int fat_start;
static u32int root_start;
static u32int root_sectors;
static u32int root_entries;
static u32int first_data_sector;
static u32int cluster_count;
static u32int sectors_per_cluster;
static dirent_t current_dirent;

static u16int read_le16( const u8int* data )
{
    return (u16int)data[0] | ((u16int)data[1] << 8);
}

static u32int read_le32( const u8int* data )
{
    return (u32int)data[0] | ((u32int)data[1] << 8) | ((u32int)data[2] << 16) | ((u32int)data[3] << 24);
}

static bool fat12_next_cluster( u16int cluster, u16int* next )
{
    u32int offset = cluster + cluster / 2;
    u32int sector = offset / FAT12_SECTOR_SIZE;
    u32int byte = offset % FAT12_SECTOR_SIZE;

    if( sector >= sectors_per_fat )
        return false;

    if( !fdc_read_sector( fat_start + sector, sector_buffer ) )
    {
        kprintf( "[ERROR] FAT12: Could not read FAT sector %u.\n", fat_start + sector );
        return false;
    }

    u8int low = sector_buffer[byte];
    u8int high;
    if( byte == FAT12_SECTOR_SIZE - 1 )
    {
        if( sector + 1 >= sectors_per_fat )
            return false;

        if( !fdc_read_sector( fat_start + sector + 1, sector_buffer ) )
        {
            kprintf( "[ERROR] FAT12: Could not read FAT sector %u.\n", fat_start + sector + 1 );
            return false;
        }

        high = sector_buffer[0];
    }
    else
    {
        high = sector_buffer[byte + 1];
    }

    u16int value = (cluster & 1) ? ((u16int)(low >> 4) | ((u16int)high << 4)) : ((u16int)low | ((u16int)(high & 0x0F) << 8));
    *next = value;

    return true;
}

static bool fat12_valid_cluster( u16int cluster )
{
    return cluster >= 2 && cluster < cluster_count + 2;
}

static void fat12_format_name( const u8int* raw, char* name )
{
    u32int length = 0;
    u32int base_end = 8;
    while( base_end && raw[base_end - 1] == ' ' )
        base_end--;

    for( u32int i = 0; i < base_end; i++ )
    {
        char c = (char)raw[i];
        name[length++] = (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
    }

    u32int extension_end = 11;
    while( extension_end > 8 && raw[extension_end - 1] == ' ' )
        extension_end--;

    if( extension_end > 8 )
    {
        name[length++] = '.';
        for( u32int i = 8; i < extension_end; i++ )
        {
            char c = (char)raw[i];
            name[length++] = (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
        }
    }

    name[length] = '\0';
}

static bool fat12_visible_entry( const u8int* raw )
{
    if( raw[0] == 0 || raw[0] == 0xE5 || raw[11] == 0x0F || (raw[11] & 0x08) )
        return false;

    if( raw[0] == '.' && (raw[1] == ' ' || raw[1] == '.') )
        return false;

    return true;
}

static bool fat12_scan_sector( const u8int* data, u32int entries, u32int* visible_index, u32int wanted, fat12_entry_t* entry, bool* end_marker )
{
    for( u32int i = 0; i < entries; i++ )
    {
        const u8int* raw = data + i * FAT12_ROOT_ENTRY_SIZE;
        if( raw[0] == 0 )
        {
            *end_marker = true;
            return false;
        }
        if( !fat12_visible_entry( raw ) )
            continue;

        if( *visible_index == wanted )
        {
            fat12_format_name( raw, entry->name );
            entry->attributes = raw[11];
            entry->cluster = read_le16( raw + 26 );
            entry->size = read_le32( raw + 28 );

            return true;
        }

        (*visible_index)++;
    }

    return false;
}

static bool fat12_find_entry( vfs_node_t* directory, u32int wanted, fat12_entry_t* entry )
{
    u32int visible_index = 0;

    if( directory->inode == 0 )
    {
        u32int processed = 0;
        for( u32int sector = 0; sector < root_sectors; sector++ )
        {
            if( !fdc_read_sector( root_start + sector, sector_buffer ) )
            {
                kprintf( "[ERROR] FAT12: Could not read root directory sector %u.\n", root_start + sector );
                return false;
            }

            u32int remaining = root_entries - processed;
            u32int entries = remaining > FAT12_SECTOR_SIZE / FAT12_ROOT_ENTRY_SIZE ? FAT12_SECTOR_SIZE / FAT12_ROOT_ENTRY_SIZE : remaining;
            bool end_marker = false;
            if( fat12_scan_sector( sector_buffer, entries, &visible_index, wanted, entry, &end_marker ) )
                return true;

            if( end_marker )
                return false;

            processed += entries;
        }

        return false;
    }

    u16int cluster = (u16int)directory->inode;
    for( u32int hops = 0; hops < cluster_count; hops++ )
    {
        if( !fat12_valid_cluster( cluster ) )
            return false;

        u32int first_sector = first_data_sector + (cluster - 2) * sectors_per_cluster;
        for( u32int sector = 0; sector < sectors_per_cluster; sector++ )
        {
            if( !fdc_read_sector( first_sector + sector, sector_buffer ) )
            {
                kprintf( "[ERROR] FAT12: Could not read directory sector %u.\n", first_sector + sector );
                return false;
            }

            bool end_marker = false;
            if( fat12_scan_sector( sector_buffer, FAT12_SECTOR_SIZE / FAT12_ROOT_ENTRY_SIZE, &visible_index, wanted, entry, &end_marker ) )
                return true;

            if( end_marker )
                return false;
        }

        u16int next;
        if( !fat12_next_cluster( cluster, &next ) || next >= 0xFF8 )
            return false;

        cluster = next;
    }

    return false;
}

static u32int fat12_read( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( (node->flags & 0x07) != FS_FILE || !buffer || offset >= node->length )
        return 0;

    if( size > node->length - offset )
        size = node->length - offset;

    u32int cluster_bytes = sectors_per_cluster * FAT12_SECTOR_SIZE;
    u32int cluster_skip = offset / cluster_bytes;
    u32int cluster_offset = offset % cluster_bytes;
    u16int cluster = (u16int)node->inode;

    if( cluster_skip >= cluster_count )
        return 0;

    for( u32int i = 0; i < cluster_skip; i++ )
    {
        u16int next;
        if( !fat12_valid_cluster( cluster ) || !fat12_next_cluster( cluster, &next ) || next >= 0xFF8 )
            return 0;
        cluster = next;
    }

    u32int copied = 0;
    u32int hops = 0;
    while( copied < size )
    {
        if( !fat12_valid_cluster( cluster ) || hops++ >= cluster_count )
            return copied;

        u32int sector = first_data_sector + (cluster - 2) * sectors_per_cluster + cluster_offset / FAT12_SECTOR_SIZE;
        u32int sector_offset = cluster_offset % FAT12_SECTOR_SIZE;
        if( !fdc_read_sector( sector, sector_buffer ) )
        {
            kprintf( "[ERROR] FAT12: Could not read data sector %u.\n", sector );
            return copied;
        }

        u32int chunk = FAT12_SECTOR_SIZE - sector_offset;
        if( chunk > size - copied )
            chunk = size - copied;

        memcpy( buffer + copied, sector_buffer + sector_offset, chunk );
        copied += chunk;
        cluster_offset += chunk;

        if( cluster_offset >= cluster_bytes && copied < size )
        {
            u16int next;
            if( !fat12_next_cluster( cluster, &next ) || next >= 0xFF8 )
                return copied;

            cluster = next;
            cluster_offset = 0;
        }
    }

    return copied;
}

static dirent_t* fat12_readdir( vfs_node_t* node, u32int index )
{
    fat12_entry_t entry;
    if( !fat12_find_entry( node, index, &entry ) )
        return 0;

    u32int i = 0;
    while( i < sizeof(current_dirent.name) - 1 && entry.name[i] )
    {
        current_dirent.name[i] = entry.name[i];
        i++;
    }

    current_dirent.name[i] = '\0';
    current_dirent.ino = entry.cluster;
    return &current_dirent;
}

static vfs_node_t* fat12_finddir( vfs_node_t* node, char* name )
{
    for( u32int index = 0; ; index++ )
    {
        fat12_entry_t entry;
        if( !fat12_find_entry( node, index, &entry ) )
            return 0;

        if( strcmp( entry.name, name ) != 0 )
            continue;

        vfs_node_t* result = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
        if( !result )
            return 0;

        memset( (u8int*)result, 0, sizeof(vfs_node_t) );
        for( u32int i = 0; i < sizeof(result->name) - 1 && entry.name[i]; i++ )
            result->name[i] = entry.name[i];

        result->inode = entry.cluster;
        result->length = entry.size;
        result->flags = (entry.attributes & 0x10) ? FS_DIRECTORY : FS_FILE;
        result->read = fat12_read;

        if( result->flags == FS_DIRECTORY )
        {
            result->readdir = fat12_readdir;
            result->finddir = fat12_finddir;
        }

        return result;
    }
}

vfs_node_t* fat12_init( void )
{
    if( !fdc_init() )
        return 0;

    if( !fdc_read_sector( 0, sector_buffer ) )
    {
        kprintf( "[WARN] FAT12: Could not read the floppy boot sector.\n" );
        return 0;
    }

    u32int bytes_per_sector = read_le16( sector_buffer + 11 );
    sectors_per_cluster = sector_buffer[13];
    u32int reserved_sectors = read_le16( sector_buffer + 14 );
    u32int fat_count = sector_buffer[16];
    root_entries = read_le16( sector_buffer + 17 );
    total_sectors = read_le16( sector_buffer + 19 );

    if( total_sectors == 0 )
        total_sectors = read_le32( sector_buffer + 32 );
    
    sectors_per_fat = read_le16( sector_buffer + 22 );
    u32int sectors_per_track = read_le16( sector_buffer + 24 );
    u32int heads = read_le16( sector_buffer + 26 );

    if( bytes_per_sector != FAT12_SECTOR_SIZE || sectors_per_cluster == 0 || (sectors_per_cluster & (sectors_per_cluster - 1)) || reserved_sectors == 0 ||
        fat_count == 0 || root_entries == 0 || sectors_per_fat == 0 || total_sectors != FAT12_DISK_SECTORS || sectors_per_track != 18 || heads != 2 || sector_buffer[510] != 0x55 || sector_buffer[511] != 0xAA )
    {
        kprintf( "[WARN] FAT12: Unsupported format; expected a 1.44 MB FAT12 volume.\n" );
        return 0;
    }

    fat_start = reserved_sectors;
    root_start = fat_start + fat_count * sectors_per_fat;
    root_sectors = (root_entries * FAT12_ROOT_ENTRY_SIZE + FAT12_SECTOR_SIZE - 1) / FAT12_SECTOR_SIZE;
    first_data_sector = root_start + root_sectors;
    if( first_data_sector >= total_sectors )
    {
        kprintf( "[ERROR] FAT12: Invalid filesystem layout.\n" );
        return 0;
    }

    cluster_count = (total_sectors - first_data_sector) / sectors_per_cluster;
    if( cluster_count == 0 || cluster_count >= 4085 || (((cluster_count + 2) * 3 + 1) / 2) > sectors_per_fat * FAT12_SECTOR_SIZE )
    {
        kprintf( "[ERROR] FAT12: FAT is too small for the volume.\n" );
        return 0;
    }

    vfs_node_t* root = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
    if( !root )
        return 0;

    memset( (u8int*)root, 0, sizeof(vfs_node_t) );
    root->name[0] = '/';
    root->name[1] = '\0';
    root->flags = FS_DIRECTORY;
    root->readdir = fat12_readdir;
    root->finddir = fat12_finddir;
    return root;
}
