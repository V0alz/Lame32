#ifndef COMMON_H
#define COMMON_H

#define _KERN_VER 17
//#define _TEST_INT

typedef unsigned long  u64int;
typedef unsigned int   u32int;
typedef          int   s32int;
typedef unsigned short u16int;
typedef          short s16int;
typedef unsigned char  u8int;
typedef          char  s8int;

void outportb( u16int port, u8int val );
u8int inportb( u16int port );
void outportw( u16int port, u16int val );
u16int inportw( u16int port );

void memset( u8int* dst, u8int val, u32int len );
void memcpy( u8int *dst, const u8int *src, u32int len );
int strcmp( const char* str1, const char* str2 );
int strlen( char *src );
char* strcpy( char* dst, const char* src );

#endif
