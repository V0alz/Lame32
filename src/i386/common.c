#include "i386/common.h"

void outportb( u16int port, u8int val )
{
    asm volatile( "outb %1, %0" : : "dN" (port), "a" (val) );
}

u8int inportb( u16int port )
{
    u8int r;
    asm volatile( "inb %1, %0" : "=a" (r) : "dN" (port) );
    return r;
}

void outportw( u16int port, u16int val )
{
    asm volatile( "outw %0, %1" : : "a" (val), "dN" (port) );
}

u16int inportw( u16int port )
{
    u16int r;
    asm volatile( "inw %1, %0" : "=a" (r) : "dN" (port) );
    return r;
}

void memset( u8int *dst, u8int val, u32int len )
{
    u8int *tmp = (u8int*)dst;
    for( ; len != 0; len--) *tmp++ = val;
}

void memcpy( u8int *dst, const u8int *src, u32int len )
{
    const u8int *sp = (const u8int *)src;
    u8int *dp = (u8int *)dst;
    for(; len != 0; len--) *dp++ = *sp++;
}

int strcmp( const char* str1, const char* str2 )
{
    while( *str1 && *str2 && (*str1++ == *str2++) );

    if( *str1 == '\0' && *str2 == '\0' )
        return 0;
    
    if( *str1 == '\0' )
        return -1;

    return 1;
}

int strlen( char *src )
{
    int i = 0;
    while( *src++ )
        i++;
    return i;
}

char* strcpy( char* dst, const char* src )
{
	while( *src != 0 )
        *dst++ = *src++;
    
	return dst;
}
