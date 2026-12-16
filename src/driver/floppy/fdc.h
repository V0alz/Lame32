#ifndef _FDC_H
#define _FDC_H

#include "../../common.h"
#include <stdbool.h>

bool fdc_init( void );
bool fdc_read_sector( u32int lba, u8int* buffer );

#endif
