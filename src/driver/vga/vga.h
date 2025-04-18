#ifndef VGA_H
#define VGA_H

#include "../../common.h"
#include <stdbool.h>

void vga_init();
void vga_put( char c );
void vga_print( char* c );
void vga_clear();
void vga_set_col( u8int bg, u8int fg );
void vga_print_hex( u32int n );
void vga_print_hexl( u32int n );
void vga_print_dec( u32int n );
u8int vga_get_curx();
u8int vga_get_cury();
void vga_set_cursor( u8int x, u8int y );

#endif
