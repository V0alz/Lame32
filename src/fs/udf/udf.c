#include "udf.h"
#include "../../common.h"
#include "../../libk/kheap.h"
#include "../../libk/kprintf.h"
#include <stdbool.h>

#define UDF_BLOCK_SIZE 2048
#define UDF_TAG_AVDP 2
#define UDF_TAG_PD 5
#define UDF_TAG_LVD 6
#define UDF_TAG_TD 8
#define UDF_TAG_FSD 0x100
#define UDF_TAG_FID 0x101
#define UDF_TAG_FE 0x105
#define UDF_TAG_EFE 0x10A
#define UDF_MAX_PARTITIONS 16
#define UDF_MAX_VOLUME_DESCRIPTORS 256
#define UDF_EXTENT_LENGTH_MASK 0x3FFFFFFF
#define UDF_EXTENT_TYPE_MASK 0xC0000000

typedef struct
{
    u32int start;
    u32int length;
    u16int number;
} udf_partition_t;

typedef struct
{
    u32int block;
    u32int length;
    u8int type;
} udf_extent_t;

typedef struct
{
    block_device_t* device;
    u32int partition_start;
    u32int partition_length;
    u32int information_length;
    u32int inline_offset;
    u16int partition_reference;
    u16int extent_count;
    u8int allocation_type;
    udf_extent_t extents[];
} udf_inode_info_t;

static dirent_t udf_current_dirent;

static u16int udf_read_le16( const u8int* data )
{
    return (u16int)data[0] | ((u16int)data[1] << 8);
}

static u32int udf_read_le32( const u8int* data )
{
    return (u32int)data[0] | ((u32int)data[1] << 8) | ((u32int)data[2] << 16) | ((u32int)data[3] << 24);
}

static u32int udf_read_u64_as_u32( const u8int* data, bool* valid )
{
    if( udf_read_le32( data + 4 ) != 0 )
    {
        *valid = false;
        return 0;
    }

    return udf_read_le32( data );
}

static bool udf_read_block( block_device_t* device, u32int block, u8int* buffer )
{
    return device && device->sector_size == UDF_BLOCK_SIZE &&
        block_device_read_sector( device, block, buffer );
}

static bool udf_tag_valid( const u8int* data, u32int size )
{
    if( size < 16 )
        return false;

    u32int checksum = 0;
    for( u32int i = 0; i < 16; i++ )
        if( i != 4 )
            checksum += data[i];

    if( (u8int)checksum != data[4] )
        return false;

    u32int crc_length = udf_read_le16( data + 10 );
    if( crc_length > size - 16 )
        return false;

    u16int crc = 0;
    for( u32int i = 0; i < crc_length; i++ )
    {
        crc ^= (u16int)data[16 + i] << 8;
        for( u32int bit = 0; bit < 8; bit++ )
            crc = (crc & 0x8000) ? (u16int)((crc << 1) ^ 0x1021) : (u16int)(crc << 1);
    }

    return crc == udf_read_le16( data + 8 );
}

static bool udf_find_vrs( block_device_t* device )
{
    bool nsr_found = false;
    u8int sector[UDF_BLOCK_SIZE];

    for( u32int block = 16; block < 64; block++ )
    {
        if( !udf_read_block( device, block, sector ) )
            return false;

        if( sector[1] == 'N' && sector[2] == 'S' && sector[3] == 'R' && (sector[4] == '0' && (sector[5] == '2' || sector[5] == '3')) )
            nsr_found = true;

        if( sector[1] == 'T' && sector[2] == 'E' && sector[3] == 'A' && sector[4] == '0' && sector[5] == '1' )
            return nsr_found;
    }

    return nsr_found;
}

static bool udf_find_volume( block_device_t* device, u32int* partition_start, u32int* partition_length, u16int* partition_number, u32int* fsd_location, u16int* fsd_partition_reference )
{
    u8int sector[UDF_BLOCK_SIZE];
    if( !udf_read_block( device, 256, sector ) ||
        udf_read_le16( sector ) != UDF_TAG_AVDP ||
        udf_read_le32( sector + 12 ) != 256 || !udf_tag_valid( sector, sizeof(sector) ) )
        return false;

    u32int sequence_length = udf_read_le32( sector + 16 ) & UDF_EXTENT_LENGTH_MASK;
    u32int sequence_start = udf_read_le32( sector + 20 );
    if( sequence_length < UDF_BLOCK_SIZE || sequence_start == 0 )
        return false;

    u32int max_descriptors = sequence_length / UDF_BLOCK_SIZE;
    if( max_descriptors > UDF_MAX_VOLUME_DESCRIPTORS )
        max_descriptors = UDF_MAX_VOLUME_DESCRIPTORS;

    udf_partition_t partitions[UDF_MAX_PARTITIONS];
    u32int partition_count = 0;
    bool logical_volume_found = false;
    u16int map_volume_sequence = 0;
    u16int map_partition_number = 0;
    u32int logical_volume_block_size = 0;
    u32int fsd_extent_length = 0;
    u32int fsd_logical_block = 0;
    u16int fsd_reference = 0;

    for( u32int index = 0; index < max_descriptors; index++ )
    {
        if( sequence_start > 0xFFFFFFFF - index ||
            !udf_read_block( device, sequence_start + index, sector ) )
            return false;

        u16int tag = udf_read_le16( sector );
        if( udf_read_le32( sector + 12 ) != sequence_start + index ||
            !udf_tag_valid( sector, sizeof(sector) ) )
            return false;
        if( tag == UDF_TAG_TD )
            break;

        if( tag == UDF_TAG_PD )
        {
            if( partition_count == UDF_MAX_PARTITIONS )
                return false;

            udf_partition_t* partition = &partitions[partition_count++];
            partition->number = udf_read_le16( sector + 22 );
            partition->start = udf_read_le32( sector + 188 );
            partition->length = udf_read_le32( sector + 192 );
        }
        else if( tag == UDF_TAG_LVD )
        {
            u32int map_length = udf_read_le32( sector + 264 );
            u32int map_count = udf_read_le32( sector + 268 );
            logical_volume_block_size = udf_read_le32( sector + 212 );
            fsd_extent_length = udf_read_le32( sector + 248 );
            fsd_logical_block = udf_read_le32( sector + 252 );
            fsd_reference = udf_read_le16( sector + 256 );

            if( logical_volume_block_size != UDF_BLOCK_SIZE ||
                map_count != 1 || map_length < 6 ||
                map_length > UDF_BLOCK_SIZE - 440 )
                return false;

            const u8int* map = sector + 440;
            if( map[0] != 1 || map[1] != 6 )
                return false;

            map_volume_sequence = udf_read_le16( map + 2 );
            map_partition_number = udf_read_le16( map + 4 );
            logical_volume_found = true;
        }
    }

    if( !logical_volume_found || fsd_extent_length == 0 )
        return false;

    bool partition_found = false;
    for( u32int i = 0; i < partition_count; i++ )
    {
        if( partitions[i].number == map_partition_number )
        {
            *partition_start = partitions[i].start;
            *partition_length = partitions[i].length;
            *partition_number = partitions[i].number;
            partition_found = true;
            break;
        }
    }

    if( !partition_found || map_volume_sequence == 0 ||
        fsd_reference != 0 || fsd_logical_block >= *partition_length )
        return false;

    *fsd_location = fsd_logical_block;
    *fsd_partition_reference = fsd_reference;
    return true;
}

static u32int udf_read_file_data( udf_inode_info_t* info, u32int offset, u32int size, u8int* buffer )
{
    if( !info || !buffer || offset >= info->information_length )
        return 0;

    if( size > info->information_length - offset )
        size = info->information_length - offset;

    if( info->allocation_type == 3 )
    {
        memcpy( buffer, (u8int*)info + info->inline_offset + offset, size );
        return size;
    }

    u32int copied = 0;
    u32int logical_offset = 0;
    u8int sector[UDF_BLOCK_SIZE];

    for( u32int i = 0; i < info->extent_count && copied < size; i++ )
    {
        udf_extent_t* extent = &info->extents[i];
        if( offset >= logical_offset + extent->length )
        {
            logical_offset += extent->length;
            continue;
        }

        u32int within_extent = offset > logical_offset ? offset - logical_offset : 0;
        u32int chunk = extent->length - within_extent;
        if( chunk > size - copied )
            chunk = size - copied;

        if( extent->type == 0 )
        {
            u32int extent_copied = 0;
            while( extent_copied < chunk )
            {
                u32int file_offset = within_extent + extent_copied;
                u32int block_offset = file_offset / UDF_BLOCK_SIZE;
                u32int byte_offset = file_offset % UDF_BLOCK_SIZE;
                if( extent->block > 0xFFFFFFFF - block_offset ||
                    info->partition_start > 0xFFFFFFFF - (extent->block + block_offset) ||
                    extent->block + block_offset >= info->partition_length )
                    return copied + extent_copied;

                if( !udf_read_block( info->device,
                        info->partition_start + extent->block + block_offset, sector ) )
                {
                    kprintf( "[ERROR] UDF: Could not read file data.\n" );
                    return copied + extent_copied;
                }

                u32int bytes = UDF_BLOCK_SIZE - byte_offset;
                if( bytes > chunk - extent_copied )
                    bytes = chunk - extent_copied;
                memcpy( buffer + copied + extent_copied, sector + byte_offset, bytes );
                extent_copied += bytes;
            }
        }
        else
            memset( buffer + copied, 0, chunk );

        copied += chunk;
        offset += chunk;
        logical_offset += extent->length;
    }

    return copied;
}

static u32int udf_read_node( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    if( (node->flags & 0x07) != FS_FILE )
        return 0;

    return udf_read_file_data( (udf_inode_info_t*)node->impl, offset, size, buffer );
}

static vfs_node_t* udf_load_inode( block_device_t* device, u32int partition_start, u32int partition_length, u16int partition_reference, u32int logical_block )
{
    if( logical_block >= partition_length || partition_start > 0xFFFFFFFF - logical_block )
        return 0;

    u8int sector[UDF_BLOCK_SIZE];
    if( !udf_read_block( device, partition_start + logical_block, sector ) || !udf_tag_valid( sector, sizeof(sector) ) )
        return 0;

    u16int tag = udf_read_le16( sector );
    if( (tag != UDF_TAG_FE && tag != UDF_TAG_EFE) ||
        udf_read_le32( sector + 12 ) != logical_block )
        return 0;

    u8int file_type = sector[27];
    if( file_type != 4 && file_type != 5 )
        return 0;

    u16int icb_flags = udf_read_le16( sector + 34 );
    if( udf_read_le16( sector + 20 ) != 4 || (icb_flags & 0x0800) )
        return 0;
    u8int allocation_type = icb_flags & 0x07;
    u32int information_length;
    u32int extended_attribute_length;
    u32int allocation_length;
    u32int allocation_offset;
    bool valid_length = true;

    information_length = udf_read_u64_as_u32( sector + 56, &valid_length );
    if( tag == UDF_TAG_FE )
    {
        extended_attribute_length = udf_read_le32( sector + 168 );
        allocation_length = udf_read_le32( sector + 172 );
        allocation_offset = 176;
    }
    else
    {
        extended_attribute_length = udf_read_le32( sector + 208 );
        allocation_length = udf_read_le32( sector + 212 );
        allocation_offset = 216;
    }

    if( !valid_length || information_length > 0x7FFFFFFF || extended_attribute_length > UDF_BLOCK_SIZE - allocation_offset )
        return 0;

    allocation_offset += extended_attribute_length;
    if( allocation_offset > UDF_BLOCK_SIZE || allocation_length > UDF_BLOCK_SIZE - allocation_offset )
        return 0;

    u32int extent_count = 0;
    u32int descriptor_size = allocation_type == 0 ? 8 : allocation_type == 1 ? 16 : 0;
    if( allocation_type == 3 )
    {
        if( allocation_length < information_length )
            return 0;
    }
    else
    {
        if( descriptor_size == 0 || allocation_length % descriptor_size != 0 )
            return 0;

        extent_count = allocation_length / descriptor_size;
    }

    u32int allocation_size = sizeof(udf_inode_info_t) + extent_count * sizeof(udf_extent_t);
    if( allocation_type == 3 )
    {
        if( allocation_size > 0xFFFFFFFF - information_length )
            return 0;

        allocation_size += information_length;
    }

    udf_inode_info_t* info = (udf_inode_info_t*)kmalloc( allocation_size );
    if( !info )
        return 0;

    memset( (u8int*)info, 0, allocation_size );
    info->device = device;
    info->partition_start = partition_start;
    info->partition_length = partition_length;
    info->information_length = information_length;
    info->partition_reference = partition_reference;
    info->allocation_type = allocation_type;

    if( allocation_type == 3 )
    {
        info->inline_offset = sizeof(udf_inode_info_t);
        memcpy( (u8int*)info + info->inline_offset, sector + allocation_offset, information_length );
    }
    else
    {
        const u8int* descriptors = sector + allocation_offset;
        u32int logical_remaining = information_length;
        for( u32int i = 0; i < extent_count; i++ )
        {
            const u8int* descriptor = descriptors + i * descriptor_size;
            u32int raw_length = udf_read_le32( descriptor );
            u32int length = raw_length & UDF_EXTENT_LENGTH_MASK;
            u32int type = raw_length & UDF_EXTENT_TYPE_MASK;
            if( type == UDF_EXTENT_TYPE_MASK )
            {
                kfree( info );
                return 0;
            }

            if( length == 0 || logical_remaining == 0 )
                continue;

            if( length > logical_remaining )
                length = logical_remaining;

            u32int block = udf_read_le32( descriptor + 4 );
            if( allocation_type == 1 )
            {
                u16int reference = udf_read_le16( descriptor + 8 );
                if( reference != partition_reference )
                {
                    kfree( info );
                    return 0;
                }
            }

            if( type == 0 && (block >= partition_length || (length + UDF_BLOCK_SIZE - 1) / UDF_BLOCK_SIZE > partition_length - block) )
            {
                kfree( info );
                return 0;
            }

            info->extents[info->extent_count].block = block;
            info->extents[info->extent_count].length = length;
            info->extents[info->extent_count].type = (u8int)(type >> 30);
            info->extent_count++;
            logical_remaining -= length;
        }

        if( logical_remaining != 0 )
        {
            kfree( info );
            return 0;
        }
    }

    vfs_node_t* node = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
    if( !node )
    {
        kfree( info );
        return 0;
    }

    memset( (u8int*)node, 0, sizeof(vfs_node_t) );
    node->inode = logical_block;
    node->length = information_length;
    node->impl = (u32int)info;
    node->flags = file_type == 4 ? FS_DIRECTORY : FS_FILE;
    node->read = udf_read_node;
    return node;
}

static bool udf_decode_name( const u8int* compressed, u32int length, char* name, u32int capacity )
{
    if( length < 2 || capacity < 2 )
        return false;

    u8int compression = compressed[0];
    u32int output = 0;
    if( compression != 8 && compression != 16 )
        return false;
    if( compression == 16 && (length - 1) % 2 != 0 )
        return false;

    for( u32int i = 1; i < length; )
    {
        u32int c = compressed[i++];
        if( compression == 16 )
        {
            c = (c << 8) | compressed[i++];
            if( c >= 0xD800 && c <= 0xDBFF )
            {
                if( i + 1 >= length )
                    return false;
                u32int low = ((u32int)compressed[i] << 8) | compressed[i + 1];
                if( low < 0xDC00 || low > 0xDFFF )
                    return false;
                i += 2;
                c = 0x10000 + ((c - 0xD800) << 10) + low - 0xDC00;
            }
            else if( c >= 0xDC00 && c <= 0xDFFF )
                return false;
        }
        if( c == '/' || c == 0 )
            return false;

        u32int bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if( bytes >= capacity - output )
            return false;
        if( bytes == 1 )
            name[output++] = (char)c;
        else
        {
            if( bytes == 2 )
                name[output++] = (char)(0xC0 | (c >> 6));
            else if( bytes == 3 )
                name[output++] = (char)(0xE0 | (c >> 12));
            else
            {
                name[output++] = (char)(0xF0 | (c >> 18));
                name[output++] = (char)(0x80 | ((c >> 12) & 0x3F));
            }
            if( bytes >= 3 )
                name[output++] = (char)(0x80 | ((c >> 6) & 0x3F));
            name[output++] = (char)(0x80 | (c & 0x3F));
        }
    }

    name[output] = '\0';
    return output > 0;
}

static bool udf_name_equals( const char* left, const char* right )
{
    while( *left && *left == *right )
    {
        left++;
        right++;
    }
    return *left == *right;
}

static bool udf_next_entry( vfs_node_t* directory, u32int* offset, char* name, u32int name_capacity, u32int* inode_block, u8int* characteristics )
{
    udf_inode_info_t* info = (udf_inode_info_t*)directory->impl;
    u8int fid[UDF_BLOCK_SIZE];
    while( *offset < directory->length )
    {
        u32int remaining = directory->length - *offset;
        if( remaining < 38 )
        {
            kprintf( "[ERROR] UDF: Truncated directory entry.\n" );
            return false;
        }
        if( udf_read_file_data( info, *offset, 38, fid ) != 38 )
            return false;

        u16int tag = udf_read_le16( fid );
        if( tag != UDF_TAG_FID )
        {
            kprintf( "[ERROR] UDF: Invalid directory entry.\n" );
            return false;
        }

        u32int implementation_length = udf_read_le16( fid + 36 );
        u32int name_length = fid[19];
        u32int record_size = 38 + implementation_length + name_length;
        record_size = (record_size + 3) & ~3;
        if( record_size > remaining || record_size > sizeof(fid) )
        {
            kprintf( "[ERROR] UDF: Invalid directory entry length.\n" );
            return false;
        }

        if( udf_read_file_data( info, *offset, record_size, fid ) != record_size )
            return false;

        if( !udf_tag_valid( fid, record_size ) )
        {
            kprintf( "[ERROR] UDF: Invalid directory entry checksum.\n" );
            return false;
        }

        u8int flags = fid[18];
        const u8int* compressed_name = fid + 38 + implementation_length;
        *offset += record_size;
        if( flags & (0x04 | 0x08 | 0x10 | 0x01) )
            continue;

        if( udf_read_le16( fid + 28 ) != info->partition_reference )
        {
            kprintf( "[ERROR] UDF: Unsupported directory entry partition.\n" );
            return false;
        }
        
        if( !udf_decode_name( compressed_name, name_length, name, name_capacity ) )
        {
            kprintf( "[WARN] UDF: Unsupported or invalid filename.\n" );
            continue;
        }

        *inode_block = udf_read_le32( fid + 24 );
        *characteristics = flags;
        return true;
    }

    return false;
}

static dirent_t* udf_readdir( vfs_node_t* directory, u32int index )
{
    if( (directory->flags & 0x07) != FS_DIRECTORY )
        return 0;

    u32int offset = 0;
    for( u32int visible = 0; ; )
    {
        char name[128];
        u32int inode_block;
        u8int characteristics;
        if( !udf_next_entry( directory, &offset, name, sizeof(name), &inode_block, &characteristics ) )
            return 0;

        if( visible++ == index )
        {
            u32int i = 0;
            while( i < sizeof(udf_current_dirent.name) - 1 && name[i] )
            {
                udf_current_dirent.name[i] = name[i];
                i++;
            }

            udf_current_dirent.name[i] = '\0';
            udf_current_dirent.ino = inode_block;
            return &udf_current_dirent;
        }
    }
}

static vfs_node_t* udf_finddir( vfs_node_t* directory, char* wanted )
{
    if( (directory->flags & 0x07) != FS_DIRECTORY || !wanted )
        return 0;

    u32int offset = 0;
    for( ;; )
    {
        char name[128];
        u32int inode_block;
        u8int characteristics;
        if( !udf_next_entry( directory, &offset, name, sizeof(name), &inode_block, &characteristics ) )
            return 0;

        if( udf_name_equals( name, wanted ) )
        {
            udf_inode_info_t* parent = (udf_inode_info_t*)directory->impl;
            vfs_node_t* child = udf_load_inode( parent->device, parent->partition_start,
                parent->partition_length, parent->partition_reference, inode_block );
            if( !child )
            {
                kprintf( "[ERROR] UDF: Invalid or unsupported file entry.\n" );
                return 0;
            }

            u32int i = 0;
            while( i < sizeof(child->name) - 1 && name[i] )
            {
                child->name[i] = name[i];
                i++;
            }

            child->name[i] = '\0';
            child->readdir = child->flags == FS_DIRECTORY ? udf_readdir : 0;
            child->finddir = child->flags == FS_DIRECTORY ? udf_finddir : 0;
            return child;
        }
    }
}

vfs_node_t* udf_init( block_device_t* device )
{
    if( !device || device->sector_size != UDF_BLOCK_SIZE || !udf_find_vrs( device ) )
        return 0;

    u32int partition_start;
    u32int partition_length;
    u16int partition_number;
    u32int fsd_location;
    u16int fsd_reference;
    if( !udf_find_volume( device, &partition_start, &partition_length, &partition_number, &fsd_location, &fsd_reference ) )
    {
        kprintf( "[WARN] UDF: Invalid or unsupported volume layout.\n" );
        return 0;
    }

    (void)partition_number;
    if( fsd_location >= partition_length ||
        partition_start > 0xFFFFFFFF - fsd_location )
        return 0;

    u8int fsd[UDF_BLOCK_SIZE];
    if( !udf_read_block( device, partition_start + fsd_location, fsd ) ||
        udf_read_le16( fsd ) != UDF_TAG_FSD ||
        udf_read_le32( fsd + 12 ) != fsd_location || !udf_tag_valid( fsd, sizeof(fsd) ) )
    {
        kprintf( "[ERROR] UDF: Invalid or unreadable file set descriptor.\n" );
        return 0;
    }

    u32int root_icb_length = udf_read_le32( fsd + 400 );
    u32int root_icb_block = udf_read_le32( fsd + 404 );
    u16int root_icb_reference = udf_read_le16( fsd + 408 );
    if( root_icb_length == 0 || root_icb_reference != fsd_reference )
    {
        kprintf( "[WARN] UDF: Unsupported root directory location.\n" );
        return 0;
    }

    vfs_node_t* root = udf_load_inode( device, partition_start, partition_length, fsd_reference, root_icb_block );
    if( !root || (root->flags & 0x07) != FS_DIRECTORY )
    {
        if( root )
        {
            void* info = (void*)root->impl;
            kfree( root );
            kfree( info );
        }
        kprintf( "[ERROR] UDF: Invalid or unsupported root directory.\n" );
        return 0;
    }

    root->name[0] = '/';
    root->name[1] = '\0';
    root->readdir = udf_readdir;
    root->finddir = udf_finddir;
    kprintf( "[INFO] UDF: Read-only volume initialized.\n" );
    
    return root;
}
