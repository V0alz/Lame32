#include "i386/pit.h"
#include "libk/kprintf.h"
#include "i386/kernel/isr.h"

volatile u32int sysTicks = 0;

void pit_handler( registers_t* r )
{
    sysTicks++;
}

void pit_wait( u32int ticks )
{
    u64int currentTicks = sysTicks;
    while( sysTicks - currentTicks < ticks );
}

u32int pit_currentTicks()
{
    return sysTicks;
}

void pit_install()
{
    outportb( PIT_PORT, PIT_BIN | PIT_MODE3 | PIT_COUNTER0 | PIT_ACCESS_BOTH );
     
    u32int div = PIT_FREQ / 1000;
    outportb( PIT_DATA, div );
    outportb( PIT_DATA, div >> 8 );

    isr_register_handler( IRQ0, pit_handler );
    kprintf( "[INFO] Timer: PIT configured for 1 ms ticks.\n" );
}
