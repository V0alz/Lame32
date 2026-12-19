#include "libk/kprintf.h"
#include "libk/vsprintf.h"
#include "i386/vga.h"
#include <stdarg.h>

void kprintf(const char *fmt, ... )
{
	static char buf[1024];

 	va_list args;
 	int i;
 
 	va_start( args, fmt );
 	i = vsprintf( buf, fmt, args );
 	va_end( args );

 	buf[i] = '\0';

 	vga_print( buf );
}
