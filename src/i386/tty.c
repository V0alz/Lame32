#include "kernel/tty.h"
#include "i386/vga.h"

void tty_init( void )
{
    vga_init();
}

void tty_put( char c )
{
    vga_put( c );
}

void tty_puts( const char* data )
{
    while( *data )
        vga_put( *data++ );
}
