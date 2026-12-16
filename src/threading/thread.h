#ifndef THREAD_H
#define THREAD_H

#include "../cpu/isr.h"
#include <stdbool.h>

typedef void (*thread_entry_t)( void* );

bool threading_init( void );
bool thread_create( thread_entry_t entry, void* argument );
void thread_exit( void );
registers_t* thread_schedule( registers_t* context );

#endif
