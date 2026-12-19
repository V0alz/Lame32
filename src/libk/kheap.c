#include "libk/kheap.h"
#include "i386/mmu/pmm.h"
#include "i386/mmu/vmm.h"
#include "libk/kprintf.h"

static void alloc_chunk( u32int start, u32int len );
static void free_chunk( heap_node_t *chunk );
static void split_chunk( heap_node_t *chunk, u32int len );
static void glue_chunk( heap_node_t *chunk );

u32int heap_max = HEAP_START;
heap_node_t* heap_first_node = 0;

void heap_init()
{
    heap_first_node = 0;
}

void* kmalloc( u32int l )
{
    l += sizeof(heap_node_t);

    heap_node_t* cur_node = heap_first_node;
    heap_node_t* prev_node = 0;
    while( cur_node )
    {
        if( cur_node->allocated == 0 && cur_node->length >= l )
        {
            split_chunk(cur_node, l);
            cur_node->allocated = 1;
            return (void*)((u32int)cur_node + sizeof(heap_node_t));
        }
        
        prev_node = cur_node;
        cur_node = cur_node->next;
    }

    u32int chunk_start;
    chunk_start = (!prev_node) ? (u32int)(heap_first_node = (heap_node_t*)HEAP_START) : (u32int)prev_node + prev_node->length;

    alloc_chunk( chunk_start, l );
    cur_node = (heap_node_t*)chunk_start;
    cur_node->prev = prev_node;
    cur_node->next = 0;
    cur_node->allocated = 1;
    cur_node->length = l;

    if( prev_node )
        prev_node->next = cur_node;

    return (void*)(chunk_start + sizeof(heap_node_t));
}

void kfree( void* p )
{
    heap_node_t* h = (heap_node_t*)((u32int)p - sizeof(heap_node_t));
    h->allocated = 0;

    glue_chunk( h );
}

static void alloc_chunk( u32int start, u32int len )
{
    while( start + len > heap_max )
    {
        u32int page = pmm_alloc_page();
        vmm_map( heap_max, page, PAGE_PRESENT | PAGE_WRITE );
        heap_max += 0x1000;
    }
}

static void free_chunk( heap_node_t* chunk )
{
    chunk->prev->next = 0;
    if( chunk->prev == 0 )
        heap_first_node = 0;

    u32int page;
    while( (heap_max - 0x1000) >= (u32int)chunk )
    {
        heap_max -= 0x1000;
        vmm_get_mapping( heap_max, &page );
        pmm_free_page( page );
        vmm_unmap( heap_max );
    }
}

static void split_chunk( heap_node_t* chunk, u32int len )
{
    if( chunk->length - len < sizeof(heap_node_t) )
        return;

    heap_node_t* chunk_new = (heap_node_t*)((u32int)chunk + chunk->length );
    chunk_new->prev = chunk;
    chunk_new->next = 0;
    chunk_new->allocated = 0;
    chunk_new->length = chunk->length - len;

    chunk->next = chunk_new;
    chunk->length = len;
}

static void glue_chunk( heap_node_t* chunk )
{
    if( chunk->next && chunk->next->allocated == 0 )
    {
        chunk->length = chunk->length + chunk->next->length;
        chunk->next->next->prev = chunk;
        chunk->next = chunk->next->next;
    }

    if( chunk->prev && chunk->prev->allocated == 0 )
    {
        chunk->prev->length = chunk->prev->length + chunk->length;
        chunk->prev->next = chunk->next;
        chunk->next->prev = chunk->prev;
        chunk = chunk->prev;
    }

    if( chunk->next == 0 )
        free_chunk( chunk );
}
