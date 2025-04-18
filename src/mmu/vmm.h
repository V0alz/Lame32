#ifndef  VMM_H
#define VMM_H

#include "../common.h"

#define PAGE_DIR_VIRTUAL_ADDR   0xFFBFF000
#define PAGE_TABLE_VIRTUAL_ADDR 0xFFC00000
#define PAGE_PRESENT            0x1
#define PAGE_WRITE              0x2
#define PAGE_USER               0x4
#define PAGE_MASK               0xFFFFF000

#define PAGE_DIR_IDX(x)((u32int)x / 1024)
#define PAGE_TABLE_IDX(x)((u32int)x % 1024)

typedef u32int page_directory_t;

void vmm_init();
void vmm_switch_page_directory( page_directory_t* page_dir );
void vmm_map( u32int va, u32int pa, u32int flags );
void vmm_unmap( u32int va );
char vmm_get_mapping( u32int va, u32int* pa );

#endif