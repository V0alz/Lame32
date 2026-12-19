#include "i386/syscall.h"

#include <errno.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <sys/types.h>

static int invoke_syscall( int number, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5 )
{
    int result;
    __asm__ volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(number), "b"(arg1), "c"(arg2), "d"(arg3), "S"(arg4), "D"(arg5)
        : "memory", "cc"
    );
    if( result < 0 )
    {
        errno = -result;
        return -1;
    }

    return result;
}

int close( int file )
{
    return invoke_syscall( SYS_CLOSE, file, 0, 0, 0, 0 );
}

int execve( char* name, char** argv, char** env )
{
    return invoke_syscall( SYS_EXECVE, (uint32_t)name, (uint32_t)argv, (uint32_t)env, 0, 0 );
}

int fork( void )
{
    return invoke_syscall( SYS_FORK, 0, 0, 0, 0, 0 );
}

int fstat( int file, struct stat* status )
{
    return invoke_syscall( SYS_FSTAT, file, (uint32_t)status, 0, 0, 0 );
}

int getpid( void )
{
    return invoke_syscall( SYS_GETPID, 0, 0, 0, 0, 0 );
}

int isatty( int file )
{
    return invoke_syscall( SYS_ISATTY, file, 0, 0, 0, 0 );
}

int kill( int pid, int signal )
{
    return invoke_syscall( SYS_KILL, pid, signal, 0, 0, 0 );
}

int link( const char* old_path, const char* new_path )
{
    return invoke_syscall( SYS_LINK, (uint32_t)old_path, (uint32_t)new_path, 0, 0, 0 );
}

int lseek( int file, int offset, int direction )
{
    return invoke_syscall( SYS_LSEEK, file, offset, direction, 0, 0 );
}

int open( const char* path, int flags, int mode )
{
    return invoke_syscall( SYS_OPEN, (uint32_t)path, flags, mode, 0, 0 );
}

int read( int file, char* buffer, int length )
{
    return invoke_syscall( SYS_READ, file, (uint32_t)buffer, length, 0, 0 );
}

caddr_t sbrk( int increment )
{
    static uint32_t current_break;
    if( !current_break )
    {
        int initial_break = invoke_syscall( SYS_BRK, 0, 0, 0, 0, 0 );
        if( initial_break < 0 )
            return (caddr_t)-1;

        current_break = (uint32_t)initial_break;
    }

    int64_t requested_break = (int64_t)current_break + increment;
    if( requested_break < 0 || requested_break > UINT32_MAX )
    {
        errno = ENOMEM;
        return (caddr_t)-1;
    }

    uint32_t next_break = (uint32_t)requested_break;
    int result = invoke_syscall( SYS_BRK, next_break, 0, 0, 0, 0 );
    if( result < 0 || (uint32_t)result != next_break )
    {
        errno = ENOMEM;
        return (void*)-1;
    }

    uint32_t previous_break = current_break;
    current_break = next_break;
    return (caddr_t)previous_break;
}

int stat( const char* path, struct stat* status )
{
    return invoke_syscall( SYS_STAT, (uint32_t)path, (uint32_t)status, 0, 0, 0 );
}

int unlink( const char* path )
{
    return invoke_syscall( SYS_UNLINK, (uint32_t)path, 0, 0, 0, 0 );
}

int wait( int* status )
{
    return invoke_syscall( SYS_WAIT, (uint32_t)status, 0, 0, 0, 0 );
}

int write( int file, const char* buffer, int length )
{
    return invoke_syscall( SYS_WRITE, file, (uint32_t)buffer, length, 0, 0 );
}

void _exit( int status )
{
    (void)invoke_syscall( SYS_EXIT, status, 0, 0, 0, 0 );
    for( ;; )
        __asm__ volatile( "pause" );
}

clock_t times( struct tms* buffer )
{
    (void)buffer;
    errno = ENOSYS;
    return (clock_t)-1;
}
