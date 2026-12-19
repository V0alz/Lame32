#include "drivers/cdrom/atapi.h"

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

static const u16int channel_io[] = { 0x1F0, 0x170 };
static const u16int channel_control[] = { 0x3F6, 0x376 };
static atapi_device_t cd_device;
static block_device_t cd_block_device;
static bool cd_device_found;
static bool init_attempted;

static bool atapi_read_sector( void* context, u32int lba, u8int* buffer );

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

block_device_t* atapi_init( void )
{
    if( init_attempted )
        return cd_device_found ? &cd_block_device : 0;

    init_attempted = true;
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
                cd_block_device.sector_size = ATAPI_SECTOR_SIZE;
                cd_block_device.context = &cd_device;
                cd_block_device.read_sector = atapi_read_sector;
                break;
            }
        }
    }

    return cd_device_found ? &cd_block_device : 0;
}

static bool atapi_read_sector( void* context, u32int lba, u8int* buffer )
{
    atapi_device_t* device = (atapi_device_t*)context;
    if( !cd_device_found || !device || !buffer )
        return false;

    u16int io = device->io;
    outportb( io + 6, 0xA0 | (device->drive << 4) );
    atapi_delay( device->control );

    if( !atapi_wait( io, false ) )
        return false;

    outportb( io + 1, 0 );
    outportb( io + 4, ATAPI_SECTOR_SIZE & 0xFF );
    outportb( io + 5, ATAPI_SECTOR_SIZE >> 8 );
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
    while( received < ATAPI_SECTOR_SIZE )
    {
        if( !atapi_wait( io, true ) )
            return false;

        u32int byte_count = inportb( io + 4 ) | ((u32int)inportb( io + 5 ) << 8);
        if( byte_count == 0 )
            return false;

        for( u32int i = 0; i < byte_count; i += 2 )
        {
            u16int word = inportw( io );
            if( received < ATAPI_SECTOR_SIZE )
                buffer[received] = (u8int)word;

            received++;

            if( i + 1 < byte_count )
            {
                if( received < ATAPI_SECTOR_SIZE )
                    buffer[received] = (u8int)(word >> 8);

                received++;
            }
        }
    }

    return atapi_wait( io, false );
}
