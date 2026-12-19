#ifndef THREAD_H
#define THREAD_H

#include "i386/kernel/isr.h"
#include "i386/mmu/vmm.h"
#include <stdbool.h>

typedef void (*thread_entry_t)( void* );

bool threading_init( void );
bool thread_create( thread_entry_t entry, void* argument );
bool thread_create_user( u32int entry, u32int stack, page_directory_t* page_directory );
void thread_exit( void );
registers_t* thread_schedule( registers_t* context );

#endif
