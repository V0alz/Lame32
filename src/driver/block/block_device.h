#ifndef BLOCK_DEVICE_H
#define BLOCK_DEVICE_H

#include "../../common.h"
#include <stdbool.h>

typedef bool (*block_device_read_sector_t)( void* context, u32int lba, u8int* buffer );

typedef struct block_device
{
    u32int sector_size;
    void* context;
    block_device_read_sector_t read_sector;
} block_device_t;

bool block_device_read_sector( block_device_t* device, u32int lba, u8int* buffer );

#endif
