#ifndef _ATAPI_H
#define _ATAPI_H

#include "../../common.h"
#include <stdbool.h>

#define ATAPI_SECTOR_SIZE 2048

bool atapi_init( void );
bool atapi_read_sector( u32int lba, u8int* buffer );

#endif
