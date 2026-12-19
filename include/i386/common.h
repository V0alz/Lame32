#ifndef COMMON_H
#define COMMON_H

#define _KERN_VER 17
//#define _TEST_INT

#include <stdint.h>

typedef uint64_t  u64int;
typedef uint32_t u32int;
typedef int32_t s32int;
typedef uint16_t u16int;
typedef int16_t s16int;
typedef uint8_t u8int;
typedef int8_t s8int;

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
