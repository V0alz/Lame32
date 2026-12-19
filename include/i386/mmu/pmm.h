#ifndef PMM_H
#define PMM_H

#include "i386/common.h"

#define PMM_STACK_ADDR 0xFF000000

void pmm_init( u32int start );
u32int pmm_alloc_page();
void pmm_free_page( u32int p );

#endif
