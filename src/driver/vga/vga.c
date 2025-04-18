#include "vga.h"

u16int* vga_vidmem = (u16int*)0xB8000;
u8int curx = 0;
u8int cury = 0;

u8int bgcol = 0;
u8int fgcol = 15;

void vga_init()
{
    curx = cury = 0;
    bgcol = 0;
    fgcol = 15;
}

static void update_cursor()
{
    u16int loc = cury * 80 + curx;
    outportb( 0x3D4, 14 );
    outportb( 0x3D5, loc >> 8 );
    outportb( 0x3D4, 15 );
    outportb( 0x3D5, loc );
}

static void scroll()
{
    u8int attrib = (bgcol << 4) | (fgcol & 0x0F);
    u16int blank = 0x20 | (attrib << 8);

    if( cury < 25 )
        return;

    int i = 0;
    for( i = 0 * 80; i < 24 * 80; i++ )
       vga_vidmem[i] = vga_vidmem[i + 80];

    for( i = 24 * 80; i < 25 * 80; i++ ) // line 25
        vga_vidmem[i] = blank;

    cury = 24;
}

void vga_put( char c )
{
    u8int attrib = (bgcol << 4) | (fgcol & 0x0F);
    u16int* loc;

    switch( c )
    {
        case 0x08: // BACKSPACE
            if( curx )
                curx--;
            break;
        case 0x09: // TAB
            curx = (curx + 4) & ~(4 - 1);
            break;
        case '\n': // New line
            curx = 0;
            cury++;
            break;
        case '\r': // Carriage return
            curx = 0;
            break;
        default:
            if( c >= ' ' )
            {
                loc = vga_vidmem + (cury * 80 + curx);
                *loc = c | (attrib << 8);
                curx++;
            }
            break;
    }

    if( curx >= 80 )
    {
        curx = 0;
        cury++;
    }

    scroll();
    update_cursor();
}

void vga_print( char* c )
{
    int i = 0;
    while( c[i] )
        vga_put( c[i++] );
}

void vga_clear()
{
    u8int attrib = (bgcol << 4) | (fgcol & 0x0F);
    u16int blank = 0x20 | (attrib << 8);

    for( int i = 0 * 80; i < 80 * 25; i++ )
        vga_vidmem[i] = blank;

    cury = 0;
    curx = 0;
    update_cursor();
}

void vga_set_col( u8int bg, u8int fg )
{
    bgcol = bg;
    fgcol = fg;
}

void vga_print_hex( u32int n )
{
    vga_print( "0x" );
    for( int i = 28, tmp = (n >> i) & 0xF; i > 0; i -= 4, tmp = (n >> i) & 0xF )
        if( !tmp )
            continue;
        else
            vga_put( ( tmp >= 0xA ) ? tmp - 0xA + 'a' : tmp + '0' );
}

void vga_print_hexl( u32int n )
{
    vga_print( "0x" );
    for( int i = 28, tmp = (n >> i) & 0xF; i >= 0; i -= 4, tmp = (n >> i) & 0xF )
        vga_put( ( tmp >= 0xA ) ? tmp - 0xA + 'a' : tmp + '0' );
}

void vga_print_dec( u32int n )
{
    if( n == 0 )
    {
        vga_put( '0' );
        return;
    }

    s32int acc = n;
    char c[32];
    int i = 0;
    while( acc > 0 )
    {
        c[i] = '0' + acc % 10;
        acc /= 10;
        i++;
    }
    c[i] = 0;

    char c2[32];
    c2[i--] = 0;
    int j = 0;
    while( i >= 0 )
        c2[i--] = c[j++];

    vga_print( c2 );
}

u8int vga_get_curx()
{
    return curx;
}

u8int vga_get_cury()
{
    return cury;
}

void vga_set_cursor( u8int x, u8int y )
{
    curx = x;
    cury = y;
    update_cursor();
}
