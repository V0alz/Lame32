#ifndef _ATAPI_H
#define _ATAPI_H

#include "drivers/block/block_device.h"

#define ATAPI_SECTOR_SIZE 2048

block_device_t* atapi_init( void );

#endif
