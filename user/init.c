#include <stdio.h>
#include <stdlib.h>

int main( void )
{
    char* allocation = malloc( 64 );
    if( !allocation )
        return 1;

    printf( "Lame32 user-mode Newlib is running: %d\n", 32 );
    free( allocation );
    return 0;
}
