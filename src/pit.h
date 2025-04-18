#ifndef _PIT_H
#define _PIT_H

#include "common.h"

#define PIT_DATA 0x40
#define PIT_PORT 0x43

#define PIT_BIN 0x00 // Binary values
#define PIT_BCD 0x01 // Binary coded decimal values

#define PIT_COUNTER0 0x00
#define PIT_COUNTER1 0x40
#define PIT_COUNTER2 0x80
#define PIT_READ_BACK 0xc0

#define PIT_LATCH 0x00
#define PIT_ACCESS_LO 0x10
#define PIT_ACCESS_HI 0x20
#define PIT_ACCESS_BOTH 0x30

#define PIT_MODE0 0x00    // Interrupt on Terminal Count
#define PIT_MODE1 0x02    // Hardware Retriggerable One-Shot
#define PIT_MODE2 0x04    // Rate Generator
#define PIT_MODE3 0x06    // Square Wave
#define PIT_MODE4 0x08    // Software Trigerred Strobe
#define PIT_MODE5 0x0a    // Hardware Trigerred Strobe

#define PIT_FREQ 1193182

void pit_install();
void pit_wait( u32int ticks );
u32int pit_currentTicks();

#endif
