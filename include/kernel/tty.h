#ifndef _K_TTY_H
#define _K_TTY_H

#include <stddef.h>

void tty_init( void );
void tty_put( char c );
void tty_puts( const char *data );

#endif