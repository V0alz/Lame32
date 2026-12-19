#ifndef KERNEL_PROCESS_H
#define KERNEL_PROCESS_H

#include "i386/common.h"
#include <stdbool.h>

bool process_start_init( const char* path );
s32int process_set_break( u32int address );

#endif
