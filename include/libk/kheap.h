#ifndef _KHEAP_H
#define _KHEAP_H

#include "i386/common.h"

#define HEAP_START 0xD0000000
#define HEAP_END   0xFFBFF000

typedef struct heap_node
{
  struct heap_node *prev, *next;
  u32int allocated : 1;
  u32int length : 31;
} heap_node_t;

void heap_init();
void* kmalloc( u32int l );
void kfree( void* p );

#endif