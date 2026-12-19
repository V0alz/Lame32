#include "drivers/floppy/fdc.h"
#include "i386/kernel/isr.h"
#include "libk/kprintf.h"
#include "i386/pit.h"
#include <stdbool.h>

#define FDC_DOR 0x3F2
#define FDC_MSR 0x3F4
#define FDC_FIFO 0x3F5
#define FDC_CCR 0x3F7
#define DMA_MASK 0x0A
#define DMA_MODE 0x0B
#define DMA_CLEAR_FF 0x0C
#define DMA_CHANNEL2_ADDR 0x04
#define DMA_CHANNEL2_COUNT 0x05
#define DMA_CHANNEL2_PAGE 0x81
#define FLOPPY_SECTORS_PER_TRACK 18
#define FLOPPY_HEADS 2
#define FLOPPY_TOTAL_SECTORS 2880

static u8int dma_buffer[512] __attribute__((aligned(512)));
static bool controller_ready;
static volatile bool irq_received;
static u8int current_cylinder;

static void fdc_irq_handler( registers_t* registers )
{
    (void)registers;
    irq_received = true;
}

static bool fdc_wait_msr( u8int mask, u8int expected )
{
    for( u32int i = 0; i < 1000000; i++ )
    {
        u8int status = inportb( FDC_MSR );
        if( (status & mask) == expected )
            return true;
        __asm__ volatile( "pause" );
    }

    return false;
}

static bool fdc_send( u8int value )
{
    if( !fdc_wait_msr( 0xC0, 0x80 ) )
        return false;

    outportb( FDC_FIFO, value );
    return true;
}

static bool fdc_receive( u8int* value )
{
    if( !fdc_wait_msr( 0xC0, 0xC0 ) )
        return false;

    *value = inportb( FDC_FIFO );
    return true;
}

static bool fdc_wait_irq( void )
{
    u32int start = pit_currentTicks();
    while( pit_currentTicks() - start < 2000 )
    {
        if( irq_received )
            return true;

        __asm__ volatile( "pause" );
    }

    return irq_received;
}

static bool fdc_sense_interrupt( u8int* status, u8int* cylinder )
{
    return fdc_send( 0x08 ) && fdc_receive( status ) && fdc_receive( cylinder );
}

static bool fdc_seek( u8int cylinder )
{
    if( cylinder == current_cylinder )
        return true;

    irq_received = false;
    if( !fdc_send( 0x0F ) || !fdc_send( 0x00 ) || !fdc_send( cylinder ) || !fdc_wait_irq() )
        return false;

    u8int status;
    u8int result_cylinder;
    if( !fdc_sense_interrupt( &status, &result_cylinder ) ||
        (status & 0x20) == 0 || result_cylinder != cylinder )
        return false;

    current_cylinder = cylinder;
    return true;
}

static bool fdc_program_dma( void )
{
    u32int address = (u32int)dma_buffer;
    if( address > 0x01000000 - sizeof(dma_buffer) || (address & 0xFFFF) > 0xFE00 )
        return false;

    outportb( DMA_MASK, 0x06 );
    outportb( DMA_CLEAR_FF, 0x00 );
    outportb( DMA_MODE, 0x46 );
    outportb( DMA_CHANNEL2_ADDR, address & 0xFF );
    outportb( DMA_CHANNEL2_ADDR, (address >> 8) & 0xFF );
    outportb( DMA_CHANNEL2_PAGE, (address >> 16) & 0xFF );
    outportb( DMA_CLEAR_FF, 0x00 );
    outportb( DMA_CHANNEL2_COUNT, 0xFF );
    outportb( DMA_CHANNEL2_COUNT, 0x01 );
    outportb( DMA_MASK, 0x02 );

    return true;
}

bool fdc_init( void )
{
    if( controller_ready )
        return true;

    outportb( 0x70, 0x10 );
    u8int drive_types = inportb( 0x71 );
    u8int drive_type = drive_types >> 4;
    if( drive_type != 4 )
    {
        kprintf( "[INFO] Floppy: No supported 1.44 MB drive was detected.\n" );
        return false;
    }

    isr_register_handler( IRQ6, fdc_irq_handler );
    outportb( FDC_DOR, 0x00 );
    pit_wait( 1 );
    irq_received = false;
    outportb( FDC_DOR, 0x0C );

    if( !fdc_wait_irq() )
    {
        kprintf( "[ERROR] FDC: Controller reset timed out.\n" );
        return false;
    }

    u8int status;
    u8int cylinder;
    for( u32int i = 0; i < 4; i++ )
    {
        if( !fdc_sense_interrupt( &status, &cylinder ) )
        {
            kprintf( "[ERROR] FDC: Could not clear reset status.\n" );
            return false;
        }
    }

    outportb( FDC_CCR, 0x00 );
    if( !fdc_send( 0x03 ) || !fdc_send( 0xDF ) || !fdc_send( 0x02 ) )
    {
        kprintf( "[ERROR] FDC: Controller setup failed.\n" );
        return false;
    }

    outportb( FDC_DOR, 0x1C );
    pit_wait( 500 );

    irq_received = false;
    if( !fdc_send( 0x07 ) || !fdc_send( 0x00 ) || !fdc_wait_irq() || !fdc_sense_interrupt( &status, &cylinder ) || (status & 0xC0) != 0 || cylinder != 0 )
    {
        kprintf( "[ERROR] FDC: Drive recalibration failed.\n" );
        return false;
    }

    current_cylinder = 0;
    controller_ready = true;
    return true;
}

bool fdc_read_sector( u32int lba, u8int* buffer )
{
    if( !buffer || lba >= FLOPPY_TOTAL_SECTORS || !fdc_init() )
        return false;

    u8int cylinder = lba / (FLOPPY_SECTORS_PER_TRACK * FLOPPY_HEADS);
    u8int head = (lba / FLOPPY_SECTORS_PER_TRACK) % FLOPPY_HEADS;
    u8int sector = (lba % FLOPPY_SECTORS_PER_TRACK) + 1;

    if( !fdc_seek( cylinder ) )
    {
        kprintf( "[ERROR] FDC: Seek to cylinder %u failed.\n", cylinder );
        return false;
    }
    if( !fdc_program_dma() )
    {
        kprintf( "[ERROR] FDC: DMA buffer is not accessible to the controller.\n" );
        return false;
    }

    u8int command[] = {
        0x46,
        head << 2,
        cylinder,
        head,
        sector,
        0x02,
        FLOPPY_SECTORS_PER_TRACK,
        0x1B,
        0xFF
    };

    for( u32int i = 0; i < sizeof(command); i++ )
        if( !fdc_send( command[i] ) )
        {
            kprintf( "[ERROR] FDC: Could not issue a read command for LBA %u.\n", lba );
            return false;
        }

    u8int result[7];
    for( u32int i = 0; i < sizeof(result); i++ )
        if( !fdc_receive( &result[i] ) )
        {
            kprintf( "[ERROR] FDC: Timed out waiting for LBA %u.\n", lba );
            return false;
        }

    if( (result[0] & 0xD8) != 0 || result[1] != 0 || result[2] != 0 )
    {
        kprintf( "[ERROR] FDC: Read of LBA %u failed (ST0=%02X, ST1=%02X, ST2=%02X, C=%u, H=%u, R=%u).\n", lba, result[0], result[1], result[2], result[3], result[4], result[5] );
        return false;
    }

    memcpy( buffer, dma_buffer, sizeof(dma_buffer) );
    return true;
}
