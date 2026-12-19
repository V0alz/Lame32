#include "drivers/block/block_device.h"

bool block_device_read_sector( block_device_t* device, u32int lba, u8int* buffer )
{
    if( !device || !device->read_sector || !buffer || device->sector_size == 0 )
        return false;

    return device->read_sector( device->context, lba, buffer );
}
